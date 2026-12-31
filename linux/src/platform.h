#pragma once
// Linux desktop integration: Trash, "show in folder", clipboard and menu/file-association install.

#include <cstdint>
#include <string>
#include <vector>

namespace Platform {

// Moves a file to the Trash (freedesktop.org Trash spec, the one Dolphin and Nautilus use).
bool MoveToTrash(const std::string& path, std::string& error);

// Opens the file manager with the file selected (org.freedesktop.FileManager1), or the folder.
void RevealInFileManager(const std::string& path);

// Copies premultiplied RGBA pixels to the clipboard as a PNG image.
bool CopyImageToClipboard(const std::vector<uint8_t>& rgbaPremul, int w, int h);
void CopyTextToClipboard(const std::string& text);

// file:// URI of an absolute path
std::string FileUri(const std::string& absPath);

// Portable folder: points libheif at the plugins that come in it
void UseBundledPlugins();

// Folder with the app's data (fonts, icons): next to the executable or in ../share/zenithview
std::string DataDir();
std::string ExecutablePath();

// Installing for the current user. The downloaded folder is copied to ~/.local/share/ZenithView (so it can be deleted
// afterwards) and added to the applications menu; a ZenithView installed by the distribution only gets the menu entry.
struct SetupState {
    enum What { Nothing, CanInstall, CanUpdate } what = Nothing;
    std::string installedVersion;
};
SetupState CheckSetup(const std::string& ownVersion);
bool Install(std::string& error);
bool MakeDefault();      // opens photos and videos with it from now on
bool IsDefault();
void Uninstall();        // the program, its menu entry and its settings
void OpenInstalled();    // turns this process into the installed copy; returns only if it could not

} // namespace Platform
