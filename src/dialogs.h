#pragma once
#include <windows.h>
#include <functional>
#include <string>

namespace PhotoPrint { class Job; }
namespace Dialogs {
enum class Kind { Info, Success, Error, Confirm, Delete, Overwrite, Progress, Accent, Print };

// All user decisions are local to the panel. Nothing in a posted window
// message or the update channel can supply a filename or confirm a deletion.
struct Prompt {
    Kind kind;
    std::wstring title, detail;
    std::wstring action=L"Aceptar";
    std::function<bool(Prompt&)> poll;
    int percent=0;
    unsigned *color=nullptr;
    PhotoPrint::Job *print=nullptr;
    bool HasCancel() const {
        return kind==Kind::Confirm || kind==Kind::Delete || kind==Kind::Overwrite || kind==Kind::Accent || kind==Kind::Print;
    }
};
enum Result { Cancel, Accept, Alternative };
Result Show(HWND owner, Prompt prompt);
}
