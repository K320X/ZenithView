// Headless integration check. Use a disposable per-process home and registry hive.
#define ZENITH_SMOKE_TESTS
struct CaptionTests;
#include "../src/main.cpp"
#include <iostream>

namespace setup = zenith_setup;
namespace video = zenith_video;
namespace fs = std::filesystem;

static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

#include "windows_caption.h"

static std::wstring readText(const std::wstring& key, const wchar_t* name) {
    wchar_t result[1024] = {};
    DWORD size = sizeof(result);
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ,
                     nullptr, result, &size) != ERROR_SUCCESS) return {};
    return result;
}

static void checkRegistration(const fs::path& dir) {
    HKEY hive = nullptr;
    check(RegLoadAppKeyW((dir / "registry.dat").c_str(), &hive, KEY_ALL_ACCESS, REG_PROCESS_APPKEY, 0)
          == ERROR_SUCCESS, "create private registry");
    check(RegOverridePredefKey(HKEY_CURRENT_USER, hive) == ERROR_SUCCESS, "isolate HKCU");
    const wchar_t* apps = L"Software\\RegisteredApplications";
    const wchar_t* jpg = L"Software\\Classes\\.jpg\\OpenWithProgids";
    const wchar_t* original = L"Software\\OtherViewer\\Capabilities";
    check(setup::SetText(apps, L"OtherViewer", original) == ERROR_SUCCESS, "seed registration");
    check(setup::SetText(jpg, L"OtherViewer.Image", L"existing") == ERROR_SUCCESS, "seed image association");
    std::wstring error;
    check(setup::Register(error) && setup::Register(error), "register and update");
    const std::wstring caps = L"Software\\ZenithView\\Capabilities";
    check(readText(apps, L"ZenithView") == caps, "app registration");
    check(readText(caps, L"ApplicationName") == L"ZenithView", "display name");
    check(readText(caps, L"ApplicationDescription") == ZENITH_WIDE(ZENITH_DESCRIPTION) &&
          readText(setup::kUninstallKey, L"Comments") == ZENITH_WIDE(ZENITH_DESCRIPTION),
          "consistent application description");
    check(setup::SetText(setup::kUninstallKey,L"DisplayName",L"Zenith View")==ERROR_SUCCESS &&
          setup::SetText(caps,L"ApplicationName",L"Zenith View")==ERROR_SUCCESS &&
          setup::SetText(setup::kOpenWithKey,L"FriendlyAppName",L"Personalizado")==ERROR_SUCCESS &&
          setup::UpgradeDisplayNames() && setup::UpgradeDisplayNames() &&
          readText(setup::kUninstallKey,L"DisplayName")==L"ZenithView" &&
          readText(caps,L"ApplicationName")==L"ZenithView" &&
          readText(setup::kOpenWithKey,L"FriendlyAppName")==L"Personalizado",
          "upgrade branding once without changing custom values");
    auto verify = [&](const wchar_t* ext, const wchar_t* id) {
        check(readText(caps + L"\\FileAssociations", ext) == id, "format association");
        const auto key = std::wstring(L"Software\\Classes\\") + id + L"\\shell\\open\\command";
        check(readText(key, nullptr) == L"\"" + setup::InstalledExe() + L"\" \"%1\"", "shell command");
    };
    for (auto ext : setup::kImageTypes) verify(ext, L"ZenithView.Image");
    for (auto ext : setup::kVideoTypes) verify(ext, L"ZenithView.Video");
    check(readText(caps + L"\\FileAssociations", L".mp3").empty(), "audio unchanged");
#ifdef ZENITH_IPHONE_PACKAGE
    {
        const auto exe=setup::InstallDir()+L"\\"+IPhoneBackup::name;
        const auto link=IPhoneBackup::Shortcut(FOLDERID_Programs);
        const auto startup=IPhoneBackup::Shortcut(FOLDERID_Startup);
        check(!fs::exists(exe) && !fs::exists(link) && !fs::exists(startup), "isolated backup files");
        IPhoneBackup::AfterUpdate();
        check(!fs::exists(exe), "portable viewer does not install backup");
        check(fs::is_directory(setup::InstallDir()), "viewer data directory exists");
        check(IPhoneBackup::Materialize(setup::InstallDir(),{}), "extract embedded Backup");
        check(IPhoneBackup::Install(), "register Backup");
        check(fs::exists(link) && !fs::exists(startup), "install shortcut without startup");
        check(IPhoneBackup::CheckedFile{}.Read(exe)==ZENITH_BACKUP_DIGEST &&
              IPhoneBackup::InstalledDigest()==ZENITH_BACKUP_DIGEST &&
              setup::FileVersion(exe)==setup::FileVersion(setup::SelfExe()), "matching embedded backup");
        check(fs::remove(link) && IPhoneBackup::Install() && !fs::exists(link), "respect removed shortcut");
        check(IPhoneBackup::Link(link,exe,false) && IPhoneBackup::Uninstall() &&
              !fs::exists(exe) && !fs::exists(link), "remove companion and own shortcut");
        check(CopyFileW(setup::SelfExe().c_str(),exe.c_str(),TRUE) && !IPhoneBackup::Install() &&
              IPhoneBackup::Uninstall() && fs::exists(exe), "keep unrelated executable");
        check(fs::remove(exe), "clean synthetic backup fixture");
        std::cout << "OK: independent Backup resource, version, digest, isolated shortcuts and uninstall\n";
    }
#endif
    setup::Unregister();
    check(readText(apps, L"ZenithView").empty() && readText(caps, L"ApplicationName").empty(), "unregister");
    check(readText(apps, L"OtherViewer") == original && readText(jpg, L"OtherViewer.Image") == L"existing",
          "keep previous handlers");
    check(RegOverridePredefKey(HKEY_CURRENT_USER, nullptr) == ERROR_SUCCESS, "restore HKCU");
    RegCloseKey(hive);
    std::cout << "OK: register, update and remove in private hive, keeping previous handlers\n";
}

static void checkVideo(const fs::path& file) {
    auto& mp = video::Api();
    std::wstring error;
    check(mp.Load(error), "load mpv");
    auto* player = mp.create();
    check(player != nullptr, "create player");
    mp.set_option_string(player, "config", "no");
    mp.set_option_string(player, "audio", "no");
    mp.set_option_string(player, "vo", "null");
    check(mp.initialize(player) >= 0, "init mpv");
    const auto path = video::ToUtf8(file.wstring());
    const char* args[] = { "loadfile", path.c_str(), nullptr };
    check(mp.command(player, args) >= 0, "load MP4");
    bool played = false;
    const auto until = GetTickCount64() + 10000;
    while (GetTickCount64() < until) {
        const auto* event = mp.wait_event(player, 0.1);
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) played = true;
        if (event->event_id == MPV_EVENT_END_FILE) {
            const auto* end = static_cast<mpv_event_end_file*>(event->data);
            if (played && end && end->reason == MPV_END_FILE_REASON_EOF) {
                mp.terminate_destroy(player);
                std::cout << "OK: MP4 played to end without a display\n";
                return;
            }
            break;
        }
    }
    mp.terminate_destroy(player);
    throw std::runtime_error("MP4 did not play to completion");
}

int wmain(int argc, wchar_t** argv) try {
    if (argc==3 && (std::wstring_view(argv[1])==L"--open" || std::wstring_view(argv[1])==L"--shift-open")) {
        MediaOpen::Launch launch;
        return launch.Forward(argv[2],nullptr,std::wstring_view(argv[1])==L"--shift-open") ? 0 : 2;
    }
    check(argc == 5, "usage: smoke <empty directory> <test.jpg> <test.mp4> <mobile.mp4>");
    const auto home = fs::absolute(argv[1]);
    check(fs::is_directory(home) && fs::is_empty(home), "need an empty directory");
    check(SetEnvironmentVariableW(L"LOCALAPPDATA", home.c_str()), "isolate settings");
    check(setup::InstalledExe() == home / "ZenithView" / "ZenithView.exe", "own executable");
    check(AppSettings::GetIniPath() == home / "ZenithView" / "settings.ini", "own settings");
    AppSettings be, after;
    check(be.accentRgb==0xff4017 && Appearance::Style().accent==0xff4017,"default Zenith orange");
    be.accentRgb=0x035af1;
    be.videoVolume = 37;
    be.windowX=be.windowY=50;
    be.windowW=528;
    be.windowH=297;
    be.Save();
    after.Load();
    check(after.windowW==528 && after.windowH==297,"remember compact 16:9 size at restart");
    check(after.accentRgb==0x035af1,"six digit accent including a leading zero");
    be.accentRgb=Appearance::Sky;
    be.Save();
    after.Load();
    check(after.accentRgb==0x9cdafa,"previous sky blue setting is preserved");
    be.accentRgb=Appearance::ZenithOrange;
    be.Save();
    check(after.videoVolume == 37 && fs::is_regular_file(home / "ZenithView" / "settings.ini"),
          "isolated settings roundtrip");
    for (const auto& entry : fs::directory_iterator(home))
        check(entry.path().filename() == L"ZenithView", "no other profile modified");
    std::cout << "OK: independent settings\n";
    check(FindResourceW(nullptr,MAKEINTRESOURCEW(200),RT_RCDATA)!=nullptr,"embedded updater");
    check(Updates::Delay(100000,100000)==86400000 && Updates::Delay(100000,186399)==1000 &&
          Updates::Delay(100000,186400)==0 && Updates::Delay(100000,90000)==0 &&
          Updates::Delay(0,200000)==0,"daily deadline, remaining time and clock change");
    check(Updates::Enabled() && Updates::ClaimCheck(100000,false) && !Updates::ClaimCheck(186399,false) &&
          Updates::ClaimCheck(186400,false),"one daily check while the viewer stays open");
    check(Updates::StartupDelayMs==5000 && Updates::ClaimCheck(186406,false,186401) &&
          !Updates::ClaimCheck(186408,false,186403) && !Updates::ClaimCheck(186410,false,186406) &&
          Updates::ClaimCheck(186413,false,186408),"new launches check after five seconds, overlapping launches share a check");
    check(Updates::ClaimCheck(186420,true) && !Updates::ClaimCheck(186422,false,186417) &&
          Updates::Delay(186420,186422,186417)==86398000,"manual check covers startup and preserves daily deadline");
    check(Updates::Write(L"Automatic",L"0") && !Updates::Enabled() && !Updates::ClaimCheck(300000,false) &&
          !Updates::ClaimCheck(300000,false,299995) && Updates::ClaimCheck(300000,true) &&
          Updates::Write(L"Automatic",L"1"),"manual check and opt out");
    std::cout << "OK: updater resource, 5 s launch, sharing, daily interval and opt out\n";
    check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "initialize COM");
    checkRegistration(home);
    {
        Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
        check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS(&wic))), "WIC");
        LoadedImage jpeg;
        check(LoadImageFile(wic.Get(), argv[2], jpeg) && jpeg.width == 320 && jpeg.height == 180 &&
              !jpeg.frames.empty() && !jpeg.frames.front().pixels.empty(), "decode 320x180 JPEG");
        check(!GetModuleHandleW(L"libmpv-2.dll"), "JPEG should not load mpv");
        std::cout << "OK: JPEG decoded before loading video engine\n";
    }
    checkVideo(argv[3]);
    CaptionTests::Run(argv[2],argv[3],argv[4]);
    CaptionTests::PlayerWindows(argv[2],argv[3],argv[4]);
    CoUninitialize();
    return 0;
} catch (const std::exception& e) {
    std::cerr << "FAIL: " << e.what() << '\n';
    return 1;
}
