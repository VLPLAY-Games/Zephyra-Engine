#include <filesystem>
// Hierarchy panel: entity tree with drag & drop re-parenting and context menus.
#include "editor.h"

static ZEntity g_rename = Z_NULL_ENTITY;
static bool g_open_rename = false;
static char g_filter[64];

struct PendingMove { ZEntity src, parent, before; bool valid; };
static PendingMove g_move;

void ed_begin_rename(ZEntity e) { g_rename = e; g_open_rename = true; }

static std::string g_prefab_drop;
static ZEntity g_prefab_parent;

static void accept_entity_drop(ZEntity parent, ZEntity before) {
    if (const ImGuiPayload *p = ImGui::AcceptDragDropPayload("ENTITY")) {
        g_move = {*(const ZEntity *)p->Data, parent, before, true};
    }
    // a prefab dragged from the Content Browser becomes a new child
    if (const ImGuiPayload *p = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
        if (icon_for_path((const char *)p->Data, false) == Icon::Prefab) { g_prefab_drop = (const char *)p->Data; g_prefab_parent = parent; }
    }
}

static void create_folder(ZEntity parent) {
    ZEntity folder = z_entity_create(&ed.scene, "New Folder", parent);
    if (auto *d = z_entity_get(&ed.scene, folder)) {
        d->mask |= Z_COMP_FOLDER;
        ed_select(folder);
        ed_begin_rename(folder);
        ed_mark_edited();
    }
}

static void context_menu(ZEntity e) {
    if (ImGui::MenuItem(ed_label("New Folder"))) create_folder(e);
    if (ImGui::BeginMenu(ed_label("Create Child"))) { ed_draw_create_menu(e); ImGui::EndMenu(); }
    ImGui::Separator();
    if (z_prefab_root_of(&ed.scene, e)) {
        if (ImGui::MenuItem(ed_label("Prefab: Apply to Prefab"))) ed_apply_prefab(e);
        if (ImGui::MenuItem(ed_label("Prefab: Revert All Overrides"))) ed_revert_prefab(e);
        if (ImGui::MenuItem(ed_label("Prefab: Unpack"))) ed_unpack_prefab(e);
        ImGui::Separator();
    }
    if (z_entity_get(&ed.scene,e)->prefab[0] && ImGui::MenuItem(ed_label("Create Prefab Variant"))) {
        std::filesystem::create_directories("Assets/Prefabs");
        std::string path="Assets/Prefabs/Variant.zprefab";
        for(int i=1;std::filesystem::exists(path);++i)path="Assets/Prefabs/Variant_"+std::to_string(i)+".zprefab";
        if(z_prefab_variant_save(&ed.scene,e,path.c_str())) { ed_rescan_assets(true); Z_INFO("Created variant %s",path.c_str()); }
    }
    if (ImGui::MenuItem(ed_label("Create Prefab"))) ed_create_prefab(e);
    ImGui::Separator();
    if (ImGui::MenuItem(ed_label("Rename"), "F2")) ed_begin_rename(e);
    if (ImGui::MenuItem(ed_label("Duplicate"), "Ctrl+D")) { ed_select(e); ed_duplicate_selected(); }
    if (ImGui::MenuItem(ed_label("Delete"), "Del")) { ed_select(e); ed_delete_selected(); }
}

static bool matches_filter(const ZEntityData *d) {
    if (!g_filter[0]) return true;
    std::string a = d->name, b = g_filter;
    for (auto &c : a) c = (char)tolower((unsigned char)c);
    for (auto &c : b) c = (char)tolower((unsigned char)c);
    return a.find(b) != std::string::npos;
}

static Icon entity_icon(const ZEntityData *d) {
    if (d->mask & Z_COMP_FOLDER) return Icon::Folder;
    if (d->mask & Z_COMP_CAMERA) return Icon::Camera;
    if (d->mask & Z_COMP_UI) return Icon::UIElement;
    if (d->mask & Z_COMP_LIGHT) return Icon::Light;
    if (d->mask & Z_COMP_TILEMAP) return Icon::Tilemap;
    if (d->mask & Z_COMP_TIMELINE) return Icon::Timeline;
    if (d->mask & Z_COMP_PARTICLES) return Icon::Particles;
    if (d->mask & Z_COMP_RIGIDBODY) return Icon::Body;
    if (d->mask & Z_COMP_ANIMATOR) return Icon::Animation;
    if ((d->mask & Z_COMP_AUDIO) && !(d->mask & Z_COMP_SPRITE)) return Icon::Audio;
    if (d->mask & Z_COMP_SPRITE) return Icon::Sprite;
    return Icon::Entity;
}

static void draw_node(ZEntity e, bool flat) {
    ZEntityData *d = z_entity_get(&ed.scene, e);
    if (!d) return;
    ImGui::PushID((int)e);

    if (!flat) {  // thin drop zone above the node: insert before it
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##gap", ImVec2(ImGui::GetContentRegionAvail().x, 3));
        if (ImGui::BeginDragDropTarget()) {
            ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + ImGui::GetItemRectSize().x, p.y + 2), IM_COL32(61, 139, 255, 255));
            accept_entity_drop(d->parent, e);
            ImGui::EndDragDropTarget();
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 3 - ImGui::GetStyle().ItemSpacing.y * 0));
    }

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen |
                               ImGuiTreeNodeFlags_FramePadding;
    if (flat || !d->first_child) flags |= ImGuiTreeNodeFlags_Leaf;
    if (ed_is_selected(e)) flags |= ImGuiTreeNodeFlags_Selected;
    bool dim = !z_entity_active_in_hierarchy(&ed.scene, e);
    if (dim) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    else if (d->prefab[0]) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.7f, 1.0f, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 2));
    bool open = ImGui::TreeNodeEx("##node", flags, "      %s", d->name);
    ImGui::PopStyleVar();
    if (dim || d->prefab[0]) ImGui::PopStyleColor();
    if (d->override_mask & ~(uint32_t)Z_OVR_TRANSFORM) {   // orange dot: this object differs from its prefab
        ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(b.x - 12, (a.y + b.y) * 0.5f), 3.5f, IM_COL32(255, 170, 60, 255));
    }

    // Icon in front of the label.
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImU32 icol = (d->mask & Z_COMP_CAMERA) ? IM_COL32(120, 200, 255, 255) : (d->mask & Z_COMP_SPRITE) ? IM_COL32(150, 220, 150, 255) : IM_COL32(180, 180, 190, 255);
    draw_icon(ImGui::GetWindowDrawList(), entity_icon(d), ImVec2(mn.x + ImGui::GetTreeNodeToLabelSpacing() * (flat ? 0.4f : 1.0f) + 3, (mn.y + mx.y) * 0.5f), 12, icol);

    if (ImGui::IsItemClicked(0) && !ImGui::IsItemToggledOpen()) {
        if (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift) ed_toggle_select(e); else ed_select(e);
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
        ZMat4 w = z_entity_world_matrix(&ed.scene, e);
        ed.cam_pos = {w.m[12], w.m[13]};
    }
    if (ImGui::BeginPopupContextItem("##ctx")) { if (!ed_is_selected(e)) ed_select(e); context_menu(e); ImGui::EndPopup(); }
    // Context actions may grow the slot array or delete this subtree.
    d = z_entity_get(&ed.scene, e);
    if (!d) { if (open) ImGui::TreePop(); ImGui::PopID(); return; }

    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload("ENTITY", &e, sizeof e);
        ImGui::TextUnformatted(d->name);
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        accept_entity_drop(e, Z_NULL_ENTITY);
        ImGui::EndDragDropTarget();
    }

    if (open) {
        if (!flat)
            for (ZEntity c = d->first_child; c;) {
                const auto *child = z_entity_get(&ed.scene, c);
                if (!child) break;
                ZEntity next = child->next_sibling;
                draw_node(c, false);
                c = next;
            }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void panel_hierarchy() {
    if (!ed.show_hierarchy) return;
    if (!ImGui::Begin(ed_label("Hierarchy"), &ed.show_hierarchy)) { ImGui::End(); return; }

    if (ImGui::Button(ed_label("+ Create"))) ImGui::OpenPopup("##create");
    if (ImGui::BeginPopup("##create")) { if (ImGui::MenuItem(ed_label("New Folder"))) create_folder(Z_NULL_ENTITY); ed_draw_create_menu(Z_NULL_ENTITY); ImGui::EndPopup(); }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", ed_text("Search..."), g_filter, sizeof g_filter);
    ImGui::Separator();

    g_move.valid = false;
    ImGui::BeginChild("##tree", ImVec2(0, 0), ImGuiChildFlags_None);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14);
    bool flat = g_filter[0] != 0;

    // Scene header row.
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.65f, 0.75f, 0.95f, 1));
    ImGui::TextUnformatted(ed.scene.name);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 2));

    if (flat) {
        for (int i = 0; i < ed.scene.count; i++) {
            ZEntityData *d = &ed.scene.slots[i];
            if (d->alive && matches_filter(d)) draw_node(z_entity_handle(d, i), true);
        }
    } else {
        for (ZEntity e = ed.scene.root_first; e;) {
            const auto *root = z_entity_get(&ed.scene, e);
            if (!root) break;
            ZEntity next = root->next_sibling;
            draw_node(e, false);
            e = next;
        }
    }

    // Empty space: drop = un-parent, click = deselect, right click = create menu.
    ImVec2 rest = ImGui::GetContentRegionAvail();
    if (rest.y < 24) rest.y = 24;
    ImGui::InvisibleButton("##empty", rest);
    if (ImGui::IsItemClicked(0)) ed_select(Z_NULL_ENTITY);
    if (ImGui::BeginDragDropTarget()) {
        accept_entity_drop(Z_NULL_ENTITY, Z_NULL_ENTITY);
        ImGui::EndDragDropTarget();
    }
    if (ImGui::BeginPopupContextItem("##emptyctx")) { if (ImGui::MenuItem(ed_label("New Folder"))) create_folder(Z_NULL_ENTITY); ed_draw_create_menu(Z_NULL_ENTITY); ImGui::EndPopup(); }

    ImGui::PopStyleVar(2);
    ImGui::EndChild();

    if (!g_prefab_drop.empty()) {
        ZEntity n = ed_instantiate_prefab(g_prefab_drop, g_prefab_parent, nullptr);
        if (n) ed_select(n);
        g_prefab_drop.clear();
    }
    if(g_move.valid&&z_actor_inherited(&ed.scene,g_move.src,0)){Z_WARN("Inherited Actor hierarchy: edit the base class");g_move.valid=false;}
    if (g_move.valid && z_entity_set_parent(&ed.scene, g_move.src, g_move.parent, g_move.before, true)) ed_mark_edited();

    if (g_open_rename) { ImGui::OpenPopup("##rename"); g_open_rename = false; }
    if (ImGui::BeginPopup("##rename")) {
        ZEntityData *d = z_entity_get(&ed.scene, g_rename);
        if (d) {
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(220);
            if (ImGui::InputText("##name", d->name, sizeof d->name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
                ed_mark_edited();
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsItemEdited()) ed_mark_edited();
        } else {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::End();
}
