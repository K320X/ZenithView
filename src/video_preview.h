#pragma once

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <system_error>
#include <utility>

namespace pachiri_video {

// A paused, video-only decoder. It never uses the player's handle, audio
// device, output window, settings or current position. Only one request can
// wait behind the frame being decoded. All transfers stay in memory.
class PreviewFrames {
public:
    struct Frame {
        int width=0, height=0;
        double seconds=0;
        std::vector<BYTE> pixels;
    };
private:
    struct State {
        std::mutex lock;
        std::condition_variable changed;
        std::atomic<bool> stop=false;
        bool running=false, requested=false;
        double seconds=0;
        std::shared_ptr<Frame> ready;
    };
    std::shared_ptr<State> state_;

    struct Decoder {
        mpv_handle* mpv=nullptr;
        ~Decoder() { if (mpv) Api().terminate_destroy(mpv); }

        bool Open(const std::wstring& path,UINT orientation,const char* time) {
            auto& api=Api();
            if (!api.command_ret || !api.free_node_contents || !(mpv=api.create())) return false;
            auto opt=[&](const char* key,const char* value) {
                return api.set_option_string(mpv,key,value)>=0;
            };
            for (auto k:{"config","audio","sub","load-scripts","terminal","input-default-bindings",
                         "ytdl","sub-auto","audio-file-auto","autoload-files","cache","hwdec"})
                opt(k,"no");
            opt("osd-level","0");
            opt("vd-lavc-threads","4");
            opt("vd-lavc-skiploopfilter","all");
            opt("vd-lavc-skipframe","nonref");
            opt("demuxer-max-bytes","2MiB");
            opt("demuxer-readahead-secs","0");
            opt("keep-open","yes");
            opt("hr-seek","yes");
            // The player has already resolved the display transform, including
            // reflected MOV tracks. Scale first to avoid rotating full 4K frames.
            std::string vf=orientation>=5 ? "scale=256:400" : "scale=400:256";
            vf+=":force_original_aspect_ratio=decrease:force_divisible_by=2";
            const auto transform=Edit::Movie::PixelFilter(orientation);
            if (*transform) vf+=","+std::string(transform);
            if (!opt("vo","null") || !opt("pause","yes") || !opt("audio","no") ||
                !opt("video-rotate","no") || !opt("vf",vf.c_str()) || !opt("start",time) ||
                api.initialize(mpv)<0) return false;
            const auto file=ToUtf8(path);
            const char* load[]={"loadfile",file.c_str(),"replace",nullptr};
            return api.command(mpv,load)>=0;
        }

        static bool Copy(const mpv_node& node,Frame& frame) {
            if (node.format!=MPV_FORMAT_NODE_MAP || !node.u.list) return false;
            const auto& map=*node.u.list;
            int64_t w=0,h=0,stride=0;
            const mpv_byte_array* buffer=nullptr;
            const char* format=nullptr;
            for (int i=0;i<map.num;++i) {
                const auto key=map.keys[i];
                const auto& v=map.values[i];
                if (v.format==MPV_FORMAT_INT64) {
                    if (!strcmp(key,"w")) w=v.u.int64;
                    if (!strcmp(key,"h")) h=v.u.int64;
                    if (!strcmp(key,"stride")) stride=v.u.int64;
                } else if (v.format==MPV_FORMAT_BYTE_ARRAY && !strcmp(key,"data")) buffer=v.u.ba;
                else if (v.format==MPV_FORMAT_STRING && !strcmp(key,"format")) format=v.u.string;
            }
            if (!format || (strcmp(format,"bgr0") && strcmp(format,"bgra")) ||
                w<=0 || h<=0 || w>512 || h>512 || stride<w*4 || stride>8192 ||
                !buffer || !buffer->data || buffer->size<size_t((h-1)*stride+w*4)) return false;
            frame.width=int(w);
            frame.height=int(h);
            frame.pixels.resize(size_t(w*h*4));
            for (int y=0;y<h;++y)
                memcpy(frame.pixels.data()+y*w*4,(BYTE*)buffer->data+y*stride,size_t(w*4));
            return true;
        }

        bool Read(const std::wstring& path,UINT orientation,Frame& frame,const State& state) {
            auto& api=Api();
            char time[40]{};
            snprintf(time,sizeof(time),"%.3f",frame.seconds);
            if (!mpv) {
                if (!Open(path,orientation,time)) return false;
            } else {
                const char* seek[]={"seek",time,"absolute+exact",nullptr};
                if (api.command(mpv,seek)<0) return false;
            }
            const auto limit=GetTickCount64()+3500;
            while (!state.stop && GetTickCount64()<limit) {
                auto event=api.wait_event(mpv,.025);
                if (!event || event->event_id==MPV_EVENT_END_FILE || event->event_id==MPV_EVENT_SHUTDOWN) break;
                if (event->event_id!=MPV_EVENT_PLAYBACK_RESTART) continue;
                const char* cmd[]={"screenshot-raw","video",nullptr};
                mpv_node result{};
                if (api.command_ret(mpv,cmd,&result)<0) break;
                const bool ok=Copy(result,frame);
                api.free_node_contents(&result);
                return ok;
            }
            return false;
        }
    };

    static void Run(std::shared_ptr<State> s,std::wstring file,UINT orientation) {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
        Decoder decoder;
        std::unique_lock lock(s->lock);
        while (s->changed.wait_for(lock,std::chrono::milliseconds(1300),[&]{return s->stop || s->requested;})) {
            if (s->stop) break;
            auto result=std::make_shared<Frame>();
            result->seconds=s->seconds;
            s->requested=false;
            lock.unlock();
            const bool ok=decoder.Read(file,orientation,*result,*s);
            lock.lock();
            // Return intermediate frames during a continuous sweep. The UI
            // keeps the closest available frame until the next one is ready.
            if (!s->stop) s->ready=std::move(result);
            if (!ok) {
                if (s->requested) s->ready=std::make_shared<Frame>();
                s->requested=false;
                break;
            }
        }
        s->running=false;
    }

public:
    ~PreviewFrames() { Reset(); }
    void Request(const std::wstring& file,UINT orientation,double seconds) {
        if (!state_) state_=std::make_shared<State>();
        auto& s=*state_;
        std::lock_guard lock(s.lock);
        s.seconds=seconds;
        s.requested=true;
        if (!s.running) {
            // The task owns only its input and mailbox. Closing a window
            // never waits for a slow or disconnected network drive.
            try {
                std::thread(Run,state_,file,orientation).detach();
                s.running=true;
            } catch (const std::system_error&) {
                s.requested=false;
                s.ready=std::make_shared<Frame>();
            }
        } else s.changed.notify_one();
    }
    std::shared_ptr<Frame> Take() {
        if (!state_) return {};
        std::lock_guard lock(state_->lock);
        return std::exchange(state_->ready,{});
    }
    void Reset() {
        if (!state_) return;
        auto old=std::move(state_);
        std::lock_guard lock(old->lock);
        old->stop=true;
        old->changed.notify_one();
    }
};

} // namespace pachiri_video
