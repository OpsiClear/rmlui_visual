#define NOMINMAX
#include <windows.h>
#include <uiautomation.h>
#include <wrl/client.h>

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct NotesWindow {
    DWORD process;
    HWND handle = nullptr;

    static BOOL CALLBACK locate(HWND window, LPARAM data) {
        auto& wanted = *reinterpret_cast<NotesWindow*>(data);
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        wchar_t title[20]{};
        if (process != wanted.process || !IsWindowVisible(window) ||
            !GetWindowTextW(window, title, 20) || std::wstring_view(title) != L"Notes") return TRUE;
        wanted.handle = window;
        return FALSE;
    }
};

struct Bstr {
    BSTR text = nullptr;
    ~Bstr() { SysFreeString(text); }
    std::wstring_view view() const { return text ? std::wstring_view(text, SysStringLen(text)) : std::wstring_view{}; }
};

ComPtr<IUIAutomationElement> find(IUIAutomation& automation, IUIAutomationElement& root, const wchar_t* name) {
    Bstr label{SysAllocString(name)};
    VARIANT value{};
    value.vt = VT_BSTR;
    value.bstrVal = label.text;
    ComPtr<IUIAutomationCondition> match;
    check(SUCCEEDED(automation.CreatePropertyCondition(UIA_NamePropertyId, value, &match)), "Create name condition");
    ComPtr<IUIAutomationElement> found;
    check(SUCCEEDED(root.FindFirst(TreeScope_Descendants, match.Get(), &found)), "Find descendant");
    return found;
}

ComPtr<IUIAutomationElement> wait_for(IUIAutomation& automation, IUIAutomationElement& root, const wchar_t* name) {
    using namespace std::chrono_literals;
    const auto end = std::chrono::steady_clock::now() + 3s;
    do {
        if (auto item = find(automation, root, name)) return item;
        std::this_thread::sleep_for(30ms);
    } while (std::chrono::steady_clock::now() < end);
    return {};
}

void verify(HWND window) {
    ComPtr<IUIAutomation> automation;
    check(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&automation))), "Create a Windows UI Automation client");
    check(UiaHasServerSideProvider(window), "Notes exposes a server-side provider");
    ComPtr<IUIAutomationElement> root;
    check(SUCCEEDED(automation->ElementFromHandle(window, &root)) && root, "Find Notes workbench window");
    auto edit = wait_for(*automation.Get(), *root.Get(), L"Search commands");
    check(edit != nullptr, "Open the Notes Command Palette before checking its emitted accessibility controls");
    // The dialog and edit use the same label. Find the edit by control type.
    CONTROLTYPEID role = 0;
    check(SUCCEEDED(edit->get_CurrentControlType(&role)), "Read search role");
    if (role != UIA_EditControlTypeId) {
        edit = wait_for(*automation.Get(), *edit.Get(), L"Search commands");
        check(edit && SUCCEEDED(edit->get_CurrentControlType(&role)) && role == UIA_EditControlTypeId,
            "The focused search field must be an edit control");
    }
    check(!find(*automation.Get(), *root.Get(), L"Camera checklist"), "Modal picker excluded underlying workbench rows");
    ComPtr<IUIAutomationValuePattern> value;
    check(SUCCEEDED(edit->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value))) && value,
        "Palette edit exposes Value");
    check(SUCCEEDED(value->SetValue(L"find draft")), "UI Automation writes the real search edit");
    auto row = wait_for(*automation.Get(), *root.Get(), L"Notes · Find draft");
    check(row != nullptr, "Find the command returned by the search");
    Bstr query;
    check(SUCCEEDED(value->get_CurrentValue(&query.text)) && query.view() == L"find draft", "Read back the applied search value");
    check(!find(*automation.Get(), *root.Get(), L"Notes · New note"), "The applied query filtered the real result list");
    ComPtr<IUIAutomationInvokePattern> command;
    check(SUCCEEDED(row->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&command))) && command &&
        SUCCEEDED(command->Invoke()), "Invoke the matched command through Windows");
    auto next = wait_for(*automation.Get(), *root.Get(), L"Find draft");
    check(next != nullptr, "Invocation opened the actual draft picker");
    check(FAILED(command->Invoke()), "A row from the replaced picker refused invocation");
    std::cout << "Notes UI Automation exposed the edit and matched row, changed the query, invoked the command and rejected its stale row.\n";
}

}

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "Pass the PID of the isolated Notes workbench with its Command Palette open.\n"; return 2; }
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized)) { std::cerr << "Cannot initialize COM\n"; return 2; }
    int result = 1;
    try {
        NotesWindow notes{static_cast<DWORD>(std::stoul(argv[1]))};
        EnumWindows(NotesWindow::locate, reinterpret_cast<LPARAM>(&notes));
        check(notes.handle != nullptr, "Expected the verified Notes process and its visible window");
        verify(notes.handle);
        result = 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; }
    CoUninitialize();
    return result;
}
