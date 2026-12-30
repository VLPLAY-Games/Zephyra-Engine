#include "save_review.h"
#include "renderer_profile.h"
#include <iostream>
#include <stdexcept>

static void check(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}
int main() {
    namespace fs = std::filesystem;
    const auto dir = fs::current_path() / "selection-fixture";
    fs::remove_all(dir);
    check(fs::create_directory(dir), "test folder already exists");
    auto file = dir/"main.zscene";
    bool writable = false;
    std::string error;
    int writes = 0;
    auto save = [&] {
        ++writes;
        std::ofstream out(file);
        out << "entity 1\ncamera 5\ncam3d 45\nend\n";
        out.close();
        return bool(out);
    };
    std::vector<PendingSave> rows{
        {"main.zscene",save},
        {"actor.zactor",[&]{return writable;},"logic.zgraph"},
        {"ignore.zmat",[]{return false;},"",false}
    };
    check(!save_selected(rows,error) && rows.size()==2 && writes==1, "partial failure");
    check(error.find("actor.zactor")!=std::string::npos,"failed row diagnostic");
    writable=true;
    check(save_selected(rows,error) && rows.size()==1 && writes==1 && error.empty(),"retry");
    rows.push_back({"logic.zgraph",save,"",false});
    rows.push_back({"actor.zactor",save,"./logic.zgraph"});
    check(!save_selected(rows,error) && writes==1,"companion conflict");
    rows.back().selected=false;
    rows.push_back({"other.zscene",save});
    check(save_selected(rows,error) && writes==2 && rows.size()==3,"independent save");
    rows={{"throwing.zgraph",[]{throw std::runtime_error("disk unavailable");return false;}}};
    check(!save_selected(rows,error)&&rows.size()==1&&rows[0].selected&&error.find("disk unavailable")!=std::string::npos,"save exception preserves dirty selection");
#ifdef _WIN32
    rows={{"Пример.zgraph",save},{"ПРИМЕР.zgraph",save}};
    check(!save_selected(rows,error)&&writes==2,"Windows Unicode case aliases cannot overwrite each other");
#endif
    RendererNeeds needs;
    needs.scan(dir);
    check(needs.profile(0)=="3D" && needs.profile(1).empty(),"3D-only");
    needs.dynamic=true;
    check(needs.profile(0)=="Mixed","dynamic loads");
    std::ofstream(dir/"flat.zactor")<<"entity 1\ncamera 5\nend\n";
    needs={};needs.scan(dir);
    check(needs.profile(0)=="Mixed" && needs.profile(2).empty(),"mixed assets");
    fs::remove(file);
    needs={};needs.scan(dir);
    check(needs.profile(0)=="2D","2D-only");
    fs::remove(dir/"flat.zactor");
    std::ofstream(dir/"dynamic.ZGRAPH") << "ZGRAPH 1\r\nnode 1 load_scene 0 0 0 0\r\n";
    needs={}; needs.scan(dir);
    check(needs.dynamic && needs.profile(0)=="Mixed", "graph dynamic loads are conservative");
    fs::remove(dir/"dynamic.ZGRAPH");
    std::ofstream(dir/"flat.ZSCENE") << "  entity 1\r\n  sprite foo\r\nend\r\n";
    needs={}; needs.scan(dir);
    check(needs.profile(0)=="2D", "case and CRLF scene scan");
    fs::remove(dir/"flat.ZSCENE");
    fs::remove(dir);
}
