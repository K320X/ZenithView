#pragma once

#include "movie_orientation.h"
#include "app_id.h"
#include <commctrl.h>
#include <commdlg.h>
#include <functional>
#include <string_view>

// Optional, on-demand conversion. Never run a program found in the video's
// directory or the current working directory. Playback needs no FFmpeg CLI.
namespace Edit {
inline std::wstring EncoderPath() {
    PWSTR dir=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles,0,nullptr,&dir))) return {};
    std::filesystem::path root(dir);
    CoTaskMemFree(dir);
    for (auto sub : {L"ffmpeg\\ffmpeg.exe",L"ffmpeg\\bin\\ffmpeg.exe"}) {
        const auto exe=(root/sub).wstring();
        if (!(GetFileAttributesW(exe.c_str())&FILE_ATTRIBUTE_DIRECTORY)) return exe;
    }
    return {};
}

inline bool CanExport(const std::wstring& path,const Movie& movie) {
    const auto ext=ToLowerW(std::filesystem::path(path).extension().wstring());
    return movie.Valid() && (ext==L".mp4" || ext==L".mov" || ext==L".m4v");
}

// Pick a new sibling, including for files opened read-only by another app.
// The final MoveFileExW also refuses to overwrite a file created in the meantime.
inline std::wstring MirrorDestination(const std::wstring& source) {
    const std::filesystem::path path(source);
    auto stem=path.stem().wstring();
    const auto ext=path.extension().wstring();
    constexpr std::wstring_view label=L" - espejo";
    if (stem.ends_with(label)) stem.resize(stem.size()-label.size());
    for (unsigned n=1;n<=999;++n) {
        std::wstring suffix(label);
        if (n>1) suffix+=L" ("+std::to_wstring(n)+L")";
        const auto candidate=path.parent_path()/(stem+suffix+ext);
        if (GetFileAttributesW(candidate.c_str())!=INVALID_FILE_ATTRIBUTES) continue;
        if (GetLastError()!=ERROR_FILE_NOT_FOUND) return {};
        return candidate.wstring();
    }
    return {};
}

// Read only FFmpeg's progress protocol and the decoded-pixel hash. Restrict
// handle inheritance to this pipe and NUL, even if a decoder is running.
class EncoderProcess {
    HANDLE child_=nullptr, pipe_=nullptr;
    std::string partial_;
public:
    std::string hash;
    double seconds=0;
    uint64_t frames=0;
    EncoderProcess()=default;
    EncoderProcess(const EncoderProcess&)=delete;
    ~EncoderProcess() { Stop(); }
    void Stop() {
        if (child_) {
            if (WaitForSingleObject(child_,0)==WAIT_TIMEOUT) {
                TerminateProcess(child_,ERROR_CANCELLED);
                WaitForSingleObject(child_,INFINITE);
            }
            CloseHandle(child_);
            child_=nullptr;
        }
        if (pipe_) { CloseHandle(pipe_); pipe_=nullptr; }
    }

    bool Start(const std::wstring& exe, const std::wstring& args) {
        Stop();
        seconds=0; frames=0; hash.clear(); partial_.clear();
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        Handle sink(CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                &sa,OPEN_EXISTING,0,nullptr));
        Handle writer(INVALID_HANDLE_VALUE);
        if (!sink || !CreatePipe(&pipe_,&writer.h,&sa,0) ||
            !SetHandleInformation(pipe_,HANDLE_FLAG_INHERIT,0)) return false;
        STARTUPINFOEXW si{};
        si.StartupInfo.cb=sizeof(si);
        si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        si.StartupInfo.hStdOutput=writer.h;
        si.StartupInfo.hStdInput=si.StartupInfo.hStdError=sink.h;
        HANDLE handles[]={writer.h,sink.h};
        SIZE_T bytes=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        std::vector<BYTE> buffer(bytes);
        si.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
        if (!InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&bytes)) return false;
        PROCESS_INFORMATION pi{};
        std::wstring command=L"\""+exe+L"\" -nostdin -loglevel error -nostats -progress pipe:1 "
                             L"-xerror -abort_on empty_output -protocol_whitelist file -noautorotate "+args;
        const auto dir=std::filesystem::path(exe).parent_path();
        const bool ok=UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                handles,sizeof(handles),nullptr,nullptr) &&
                      CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,TRUE,
                                     CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS|EXTENDED_STARTUPINFO_PRESENT,
                                     nullptr,dir.c_str(),&si.StartupInfo,&pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        if (!ok) return false;
        CloseHandle(pi.hThread);
        child_=pi.hProcess;
        return true;
    }

    // Poll on the dialog timer. Drain once more after exit so an entire
    // short clip finishing between two ticks cannot lose its last report.
    bool Finished(bool& success) {
        success=false;
        if (!child_) return true;
        const bool finished=WaitForSingleObject(child_,0)==WAIT_OBJECT_0;
        char buf[4096];
        DWORD avail=0,n=0;
        while (PeekNamedPipe(pipe_,nullptr,0,nullptr,&avail,nullptr) && avail &&
               ReadFile(pipe_,buf,(std::min)(avail,DWORD(sizeof(buf))),&n,nullptr) && n) {
            partial_.append(buf,n);
            size_t end;
            while ((end=partial_.find('\n'))!=std::string::npos) {
                auto line=partial_.substr(0,end);
                partial_.erase(0,end+1);
                if (!line.empty() && line.back()=='\r') line.pop_back();
                if (line.starts_with("out_time_us=")) seconds=std::strtoll(line.c_str()+12,nullptr,10)/1000000.;
                if (line.starts_with("frame=")) frames=std::strtoull(line.c_str()+6,nullptr,10);
                if (line.starts_with("SHA256=") && line.size()==71) hash=line.substr(7);
            }
            if (partial_.size()>8192) partial_.clear();
        }
        if (!finished) return false;
        DWORD code=0;
        success=GetExitCodeProcess(child_,&code) && !code && frames;
        Stop();
        return true;
    }
};

class MovieCopy {
    const std::wstring source_, destination_, exe_;
    const Movie movie_;
    const bool lossless_;
    const double duration_;
    Stage file_;
    EncoderProcess process_;
    std::string expected_;
    uint64_t frames_=0;
    Stamp encoded_;
    static constexpr auto hashOutput=L" -c:v rawvideo -pix_fmt + -fps_mode passthrough -f hash -hash sha256 pipe:1";
    bool Fail(const wchar_t* reason) {
        error=reason;
        process_.Stop();
        return false;
    }
public:
    const wchar_t* error=nullptr;
    bool saved=false;
    MovieCopy(const std::wstring& source,const Movie& movie,const std::wstring& destination,
              bool lossless,double duration)
        : source_(source),destination_(destination),exe_(EncoderPath()),movie_(movie),
          lossless_(lossless),duration_(duration),file_(destination) {}

    bool Begin() {
        namespace fs=std::filesystem;
        if (exe_.empty()) return Fail(L"No se encontró FFmpeg en Archivos de programa");
        const auto ext=ToLowerW(fs::path(source_).extension().wstring());
        if (!CanExport(source_,movie_) || !movie_.stamp.Matches(source_) ||
            !fs::path(source_).is_absolute() || source_.find(L'"')!=source_.npos)
            return Fail(L"El vídeo ha cambiado o es incompatible. Vuelve a abrirlo");
        if (file_.path.empty() || !fs::path(destination_).is_absolute() ||
            ToLowerW(fs::path(destination_).extension().wstring())!=ext ||
            GetFileAttributesW(destination_.c_str())!=INVALID_FILE_ATTRIBUTES)
            return Fail(L"Elige un nombre nuevo en una carpeta con permiso de escritura");
        const char* filter=Movie::PixelFilter(movie_.orientation);
        std::wstring pixels=*filter ? std::wstring(filter,filter+strlen(filter)) : L"null";
        // vflip can pass negative line strides to libx265 (including
        // 10-bit MOV). Materialize the flipped frame before encoding it.
        if (pixels.ends_with(L"vflip")) pixels+=L",copy";
        // Never ask the decoder to guess a rotation. Omit cover art (which
        // would show the old orientation) and copy audio and subtitles.
        std::wstring args=L"-y -display_rotation:V:0 0 -f mov -i \""+source_+
            L"\" -map 0:V:0 -map 0:a? -map 0:s? -map_metadata 0 -map_chapters 0 -c:a copy -c:s copy "
            L"-filter:v:0 "+pixels+L" -fps_mode:v:0 passthrough -preset:v:0 fast ";
        args+=lossless_ ?
            L"-c:v:0 libx265 -pix_fmt:v:0 + -x265-params:v:0 lossless=1:log-level=error -tag:v:0 hvc1 " :
            L"-c:v:0 libx264 -pix_fmt:v:0 yuv420p -crf:v:0 14 -tag:v:0 avc1 ";
        args+=L"-movflags +faststart+use_metadata_tags -f ";
        args+=ext==L".mov" ? L"mov" : L"mp4";
        args+=L" \""+file_.path+L"\"";
        // The second output hashes the transformed source pixels, without
        // any encoder in between. Require the exact same native pixel format.
        if (lossless_) args+=L" -map 0:V:0 -vf "+pixels+hashOutput;
        return process_.Start(exe_,args) || Fail(L"No se pudo iniciar FFmpeg");
    }

    bool Verifying() const { return !expected_.empty(); }
    Stamp OutputStamp() const { return saved ? encoded_ : Stamp{}; }
    int Progress() const {
        if (saved) return 100;
        const double ratio=duration_>0 ? std::clamp(process_.seconds/duration_,0.,1.) : 0.;
        return Verifying() ? 80+int(19*ratio) : int((lossless_ ? 79 : 99)*ratio);
    }

    // True means work is still in progress. Never publish a partial file
    // or overwrite a destination created while the encoder was working.
    bool Poll() {
        bool ok=false;
        if (!process_.Finished(ok)) return true;
        if (!ok) return Fail(L"Error al procesar el vídeo. Comprueba el formato y el espacio disponible");
        if (!movie_.stamp.Matches(source_)) return Fail(L"El archivo de origen ha cambiado");
        if (!Verifying()) {
            const auto track=Movie::ReadTrack(file_.path);
            if (!track.Valid() || track.orientation!=1)
                return Fail(L"No se pudo comprobar la orientación de la copia");
            encoded_=track.stamp;
            if (lossless_) {
                if (process_.hash.empty()) return Fail(L"No se pudieron comprobar los fotogramas de origen");
                expected_=process_.hash;
                frames_=process_.frames;
                return process_.Start(exe_,L"-f mov -i \""+file_.path+L"\" -map 0:V:0"+hashOutput) ||
                       Fail(L"No se pudo comprobar la copia sin pérdida");
            }
        } else if (expected_!=process_.hash || frames_!=process_.frames) {
            return Fail(L"La copia no conserva exactamente los fotogramas");
        }
        if (!encoded_.Matches(file_.path) || !MoveFileExW(file_.path.c_str(),destination_.c_str(),MOVEFILE_WRITE_THROUGH))
            return Fail(L"No se pudo guardar la copia. Comprueba el nombre y los permisos");
        file_.path.clear();
        saved=true;
        SHChangeNotify(SHCNE_CREATE,SHCNF_PATHW|SHCNF_FLUSHNOWAIT,destination_.c_str(),nullptr);
        return false;
    }

    static HRESULT CALLBACK ProgressEvent(HWND dialog,UINT event,WPARAM,LPARAM,LONG_PTR data) {
        auto& self=*reinterpret_cast<MovieCopy*>(data);
        if (event==TDN_TIMER && !self.saved && !self.error) {
            const bool checking=self.Verifying();
            const bool busy=self.Poll();
            if (!checking && self.Verifying())
                SendMessageW(dialog,TDM_SET_ELEMENT_TEXT,TDE_MAIN_INSTRUCTION,(LPARAM)L"Comprobando los fotogramas…");
            SendMessageW(dialog,TDM_SET_PROGRESS_BAR_POS,self.Progress(),0);
            if (!busy) PostMessageW(dialog,TDM_CLICK_BUTTON,IDCANCEL,0);
        }
        return S_OK;
    }

#ifdef ZENITH_SMOKE_TESTS
    inline static std::function<void(MovieCopy&)> testProgress;
#endif
    void Run(HWND owner,bool mirror=false) {
        if (!Begin()) return;
#ifdef ZENITH_SMOKE_TESTS
        if (testProgress) { testProgress(*this); return; }
#endif
        TASKDIALOGCONFIG cfg{};
        cfg.cbSize=sizeof(cfg);
        cfg.hwndParent=owner;
        cfg.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_POSITION_RELATIVE_TO_WINDOW|TDF_SHOW_PROGRESS_BAR|TDF_CALLBACK_TIMER;
        cfg.dwCommonButtons=TDCBF_CANCEL_BUTTON;
        cfg.pszWindowTitle=ZENITH_TITLE;
        cfg.pszMainInstruction=lossless_ ? L"Guardando copia sin pérdida · HEVC" : L"Guardando copia compatible · H.264";
        std::wstring description;
        if (mirror) description=L"Se abrirá la copia en espejo al terminar. El original se conserva.\n\n";
        description+=lossless_ ? L"El archivo puede ocupar mucho más. Al terminar se comprobarán los fotogramas." :
                                  L"El vídeo se guarda con calidad alta. La compresión puede reducir el detalle.";
        cfg.pszContent=description.c_str();
        cfg.pfCallback=ProgressEvent;
        cfg.lpCallbackData=reinterpret_cast<LONG_PTR>(this);
        if (FAILED(TaskDialogIndirect(&cfg,nullptr,nullptr,nullptr))) Fail(L"No se pudo mostrar el progreso");
        process_.Stop();
    }
};

inline std::wstring ChooseCopyPath(HWND owner,const std::wstring& source,bool lossless) {
    namespace fs=std::filesystem;
    const auto path=fs::path(source);
    const auto dir=path.parent_path().wstring(), ext=path.extension().wstring();
    const auto name=path.stem().wstring()+(lossless ? L" - sin pérdida" : L" - compatible")+ext;
    std::wstring filter=L"Vídeo (*"+ext+L")";
    filter.push_back(0);
    filter+=L"*"+ext;
    filter.push_back(0);
    wchar_t file[8192]{};
    if (name.size()>=std::size(file)) return {};
    std::copy(name.begin(),name.end(),file);
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);
    dialog.hwndOwner=owner;
    dialog.lpstrTitle=lossless ? L"Guardar copia sin pérdida (HEVC)" : L"Guardar copia compatible (H.264)";
    dialog.lpstrInitialDir=dir.c_str();
    dialog.lpstrFile=file;
    dialog.nMaxFile=(DWORD)std::size(file);
    dialog.lpstrFilter=filter.c_str();
    dialog.lpstrDefExt=ext.c_str()+1;
    dialog.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_HIDEREADONLY|OFN_EXPLORER|OFN_NOTESTFILECREATE;
    while (GetSaveFileNameW(&dialog)) {
        if (GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES &&
            ToLowerW(fs::path(file).extension().wstring())==ToLowerW(ext)) return file;
        auto message=L"Elige un nombre que esté libre y conserva la extensión "+ext+L".";
        MessageBoxW(owner,message.c_str(),ZENITH_TITLE,MB_OK|MB_ICONINFORMATION);
    }
    return {};
}
} // namespace Edit
