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

// Read only FFmpeg's progress protocol and the per-stream hashes. Restrict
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
                // streamhash v1 writes e.g. "1,a,SHA256=...". Include stream
                // number and type when verifying copied audio and subtitles.
                const auto digest=line.find(",SHA256=");
                if (digest!=std::string::npos && line.size()==digest+72 &&
                    line.find_first_not_of("0123456789abcdefABCDEF",digest+8)==std::string::npos)
                    hash+=line+'\n';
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
    bool replace_=false, ready_=false;
    std::wstring HashOutput() const {
        if (!replace_) return L" -c:v rawvideo -pix_fmt + -fps_mode passthrough -f hash -hash sha256 pipe:1";
        return L" -map 0:a? -map 0:s? -map 0:d? -c:a copy -c:s copy -c:d copy "
               L"-c:v rawvideo -pix_fmt + -fps_mode:v:0 passthrough -f streamhash -format_version 1 -hash sha256 pipe:1";
    }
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

    // Only this constructor permits replacement. A lossy export can never
    // become the original, even if a save dialog returns the source path.
    MovieCopy(const std::wstring& source,const Movie& movie,double duration)
        : MovieCopy(source,movie,source,true,duration) { replace_=true; }

    bool Begin() {
        namespace fs=std::filesystem;
        if (exe_.empty()) return Fail(L"No se encontró FFmpeg en Archivos de programa");
        const auto ext=ToLowerW(fs::path(source_).extension().wstring());
        if (!CanExport(source_,movie_) || !movie_.stamp.Matches(source_) ||
            !fs::path(source_).is_absolute() || source_.find(L'"')!=source_.npos)
            return Fail(L"El vídeo ha cambiado o es incompatible. Vuelve a abrirlo");
        if (file_.path.empty() || !fs::path(destination_).is_absolute() ||
            ToLowerW(fs::path(destination_).extension().wstring())!=ext ||
            (replace_ ? !Writable(source_) : GetFileAttributesW(destination_.c_str())!=INVALID_FILE_ATTRIBUTES))
            return Fail(replace_ ? L"No se puede escribir en esta carpeta o el vídeo es de solo lectura" :
                                   L"Elige un nombre nuevo en una carpeta con permiso de escritura");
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
        if (replace_) args+=L"-map 0:d? -c:d copy ";
        args+=L"-movflags +faststart+use_metadata_tags -f ";
        args+=ext==L".mov" ? L"mov" : L"mp4";
        args+=L" \""+file_.path+L"\"";
        // The second output hashes the transformed source pixels, without
        // any encoder in between. Require the exact same native pixel format.
        if (lossless_) args+=L" -map 0:V:0 -vf "+pixels+HashOutput();
        return process_.Start(exe_,args) || Fail(L"No se pudo iniciar FFmpeg");
    }

    bool Verifying() const { return !expected_.empty(); }
    bool Ready() const { return ready_ && replace_ && !error; }
    // The player releases its read handle only after both passes completed.
    // Keep a rollback file until the final path is verified, then remove it.
    bool Commit() {
        if (!Ready() || !encoded_.Matches(file_.path) || !movie_.stamp.Matches(source_))
            return Fail(L"El vídeo ha cambiado. Vuelve a abrirlo antes de editar");
        ready_=false;
        FileUndo rollback;
        if (!rollback.Commit(source_,movie_.stamp,file_))
            return Fail(L"No se pudo sustituir el vídeo. Comprueba los permisos y si otra aplicación lo bloquea");
        const auto final=Movie::ReadTrack(source_);
        if (!final.Valid() || final.orientation!=1 || final.stamp.size!=encoded_.size) {
            if (rollback.Restore(source_)) return Fail(L"Falló la comprobación final. Se recuperó el original");
            // Never remove the only recovery copy after a rollback failure.
            rollback.backup.clear();
            return Fail(L"No se pudo restaurar el original. Conserva el archivo .undo de esta carpeta");
        }
        saved=true;
        return true;
    }
    int Progress() const {
        if (saved || Ready()) return 100;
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
                if (process_.hash.empty() || (replace_ && !process_.hash.starts_with("0,v,SHA256=")))
                    return Fail(L"No se pudieron comprobar los fotogramas de origen");
                expected_=process_.hash;
                frames_=process_.frames;
                return process_.Start(exe_,L"-f mov -i \""+file_.path+L"\" -map 0:V:0"+HashOutput()) ||
                       Fail(L"No se pudo comprobar la copia sin pérdida");
            }
        } else if (expected_!=process_.hash || frames_!=process_.frames) {
            return Fail(L"Las pistas verificadas no coinciden. El original se conserva");
        }
        if (replace_) { ready_=true; return false; }
        if (!encoded_.Matches(file_.path) || !MoveFileExW(file_.path.c_str(),destination_.c_str(),MOVEFILE_WRITE_THROUGH))
            return Fail(L"No se pudo guardar la copia. Comprueba el nombre y los permisos");
        file_.path.clear();
        saved=true;
        SHChangeNotify(SHCNE_CREATE,SHCNF_PATHW|SHCNF_FLUSHNOWAIT,destination_.c_str(),nullptr);
        return false;
    }

    static HRESULT CALLBACK ProgressEvent(HWND dialog,UINT event,WPARAM,LPARAM,LONG_PTR data) {
        auto& self=*reinterpret_cast<MovieCopy*>(data);
        if (event==TDN_TIMER && !self.saved && !self.Ready() && !self.error) {
            const bool checking=self.Verifying();
            const bool busy=self.Poll();
            if (!checking && self.Verifying())
                SendMessageW(dialog,TDM_SET_ELEMENT_TEXT,TDE_MAIN_INSTRUCTION,
                             (LPARAM)(self.replace_ ? L"Comprobando vídeo y audio…" : L"Comprobando los fotogramas…"));
            SendMessageW(dialog,TDM_SET_PROGRESS_BAR_POS,self.Progress(),0);
            if (!busy) PostMessageW(dialog,TDM_CLICK_BUTTON,IDCANCEL,0);
        }
        return S_OK;
    }

#ifdef ZENITH_SMOKE_TESTS
    inline static std::function<void(MovieCopy&)> testProgress;
#endif
    void Run(HWND owner,bool keepCurrent=false) {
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
        if (replace_) {
            cfg.pszMainInstruction=keepCurrent ? L"Fijando el espejo actual · HEVC" : L"Volteando sin pérdida · HEVC";
            description=L"Se sustituirá el vídeo original solo después de comprobar el resultado. Puedes cancelar.\n\n";
        }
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
