#pragma once
#include <string>
struct AssetCapability {
    const char *extension,*name,*editor;
    bool source_editable;
};
const AssetCapability &asset_capability(const std::string &path);
bool asset_validate_document(const std::string &path,std::string &error);
struct AssetDocument {
    std::string asset,path,text,saved,disk,error;
    bool disk_exists=false,editable=false;
    bool open(const std::string &source);
    bool dirty() const { return text!=saved; }
    bool save();
};
