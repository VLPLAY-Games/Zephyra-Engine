#pragma once
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
inline bool register_project_association(const std::filesystem::path &editor) {
    auto set=[](const wchar_t *path,const std::wstring &value) {
        HKEY key=nullptr;
        if(RegCreateKeyExW(HKEY_CURRENT_USER,path,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS) return false;
        auto status=RegSetValueExW(key,nullptr,0,REG_SZ,(const BYTE*)value.c_str(),DWORD((value.size()+1)*sizeof(wchar_t)));
        RegCloseKey(key); return status==ERROR_SUCCESS;
    };
    bool ok=set(L"Software\\Classes\\.zproject",L"Zephyra.Project") &&
        set(L"Software\\Classes\\Zephyra.Project",L"Zephyra Engine Project") &&
        set(L"Software\\Classes\\Zephyra.Project\\DefaultIcon",L"\""+editor.wstring()+L"\",0") &&
        set(L"Software\\Classes\\Zephyra.Project\\shell\\open\\command",L"\""+editor.wstring()+L"\" \"%1\"");
    if(ok) SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
    return ok;
}
#endif
