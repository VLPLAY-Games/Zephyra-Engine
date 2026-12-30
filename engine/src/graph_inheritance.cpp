#include "zephyra/graph.h"
#include <vector>
#include <string>
#include <filesystem>
#include <algorithm>
#include <cstring>
namespace {
std::string canonical(const char *p) {
    std::error_code ec;
    auto v = std::filesystem::weakly_canonical(p, ec);
    return ec ? std::string(p) : v.generic_string();
}
bool resolve(const ZGraph *l, ZGraph *out, std::vector<std::string> &stack) {
    if (!l->parent[0]) {
        for (int i = 0; i < l->node_count; i++)
            if (l->nodes[i].type == ZN_CALL_PARENT)
                return false;
        ZGraph copy = *l;
        copy.nodes = (ZGraphNode *)z_alloc(sizeof(ZGraphNode) * l->node_count);
        copy.links = (ZGraphLink *)z_alloc(sizeof(ZGraphLink) * l->link_count);
        if (l->node_count)
            memcpy(copy.nodes, l->nodes, sizeof(ZGraphNode) * l->node_count);
        if (l->link_count)
            memcpy(copy.links, l->links, sizeof(ZGraphLink) * l->link_count);
        copy.node_cap = copy.node_count;
        copy.link_cap = copy.link_count;
        z_graph_free(out);
        *out = copy;
        return true;
    }
    if (stack.size() >= 16)
        return false;
    auto path = canonical(l->path);
    if (std::find(stack.begin(), stack.end(), path) != stack.end())
        return false;
    stack.push_back(path);
    ZGraph r;
    z_graph_init(&r, l->name);
    bool ok = true;
    if (l->parent[0]) {
        ZGraph base;
        z_graph_init(&base, "");
        ok = z_graph_load(&base, l->parent) && resolve(&base, &r, stack);
        z_graph_free(&base);
    }
    stack.pop_back();
    if (!ok) {
        z_graph_free(&r);
        return false;
    }
    // Hide ancestor-private entry points one level deeper before introducing this parent.
    for (int i = 0; i < r.node_count; i++)
        if (r.nodes[i].text[0] == '@' && (r.nodes[i].type == ZN_FUNCTION || r.nodes[i].type == ZN_CALL_FUNCTION)) {
            char name[128];
            if (strlen(r.nodes[i].text) + 10 >= sizeof name) {
                z_graph_free(&r);
                return false;
            }
            memcpy(name, "@ancestor/", 10);
            memcpy(name + 10, r.nodes[i].text, strlen(r.nodes[i].text) + 1);
            snprintf(r.nodes[i].text, sizeof r.nodes[i].text, "%s", name);
        }
    int base_count = r.node_count;
    std::vector<int> ids(l->node_count), vars(l->var_count);
    for (int i = 0; i < l->var_count; i++) {
        int v = -1;
        for (int j = 0; j < r.var_count; j++)
            if (!strcmp(r.vars[j].name, l->vars[i].name)&&!strcmp(r.vars[j].owner,l->vars[i].owner))
                v = j;
        if(v<0&&(l->vars[i].role==Z_VAR_INPUT||l->vars[i].role==Z_VAR_OUTPUT))for(int j=0;j<r.node_count;j++)if(r.nodes[j].type==ZN_FUNCTION&&!strcmp(r.nodes[j].text,l->vars[i].owner)){z_graph_free(&r);return false;}
        if(v>=0&&r.vars[v].role!=l->vars[i].role){z_graph_free(&r);return false;}
        if (v < 0)
            v = z_graph_add_var(&r, l->vars[i].name, l->vars[i].def);
        else {if(r.vars[v].value.type!=l->vars[i].value.type||r.vars[v].value.element_type!=l->vars[i].value.element_type||strcmp(r.vars[v].value.identity,l->vars[i].value.identity)){z_graph_free(&r);return false;}
            r.vars[v].def = l->vars[i].def;}
        if (v < 0) {
            z_graph_free(&r);
            return false;
        }
        r.vars[v]=l->vars[i];
        vars[i] = v;
    }
    // Preserve base bodies as private functions. Child event/function definitions override their public entry.
    std::vector<int> update_data;
    for (int i = 0; i < base_count; i++) {
        auto &b = r.nodes[i];
        bool overridden = false;
        for (int j = 0; j < l->node_count; j++) {
            auto &n = l->nodes[j];
            if (z_node_is_event(b.type) && n.type == b.type && n.ivalue == b.ivalue)
                overridden = true;
            if (b.type == ZN_FUNCTION && n.type == ZN_FUNCTION && !strcmp(b.text, n.text))
                overridden = true;
        }
        if (overridden) {
            std::string key = b.type == ZN_FUNCTION
                                  ? std::string(b.text)
                                  : std::string(z_node_def(b.type)->key) +
                                        (b.type == ZN_ON_KEY_PRESSED ? "_" + std::to_string(b.ivalue) : "");
            if (b.type == ZN_ON_UPDATE)
                update_data.push_back(b.id);
            b.type = ZN_FUNCTION;
            snprintf(b.text, sizeof b.text, "@parent/%s", key.c_str());
        }
    }
    for (int old : update_data) {
        int id = z_graph_add_node(&r, ZN_DELTA_TIME, 0, 0);
        if (id < 0) {
            z_graph_free(&r);
            return false;
        }
        for (int i = 0; i < r.link_count; i++)
            if (r.links[i].from_node == old && r.links[i].from_pin == 1) {
                r.links[i].from_node = id;
                r.links[i].from_pin = 0;
            }
    }
    for (int i = 0; i < l->node_count; i++) {
        const auto &n = l->nodes[i];
        int id = z_graph_add_node(&r, n.type, n.x, n.y);
        if (id < 0) {
            z_graph_free(&r);
            return false;
        }
        ids[i] = id;
        auto *d = z_graph_find_node(&r, id);
        *d = n;
        d->id = id;
        if (n.type == ZN_GET_VAR || n.type == ZN_SET_VAR) {
            if (n.ivalue >= 0 && n.ivalue < l->var_count)
                d->ivalue = vars[n.ivalue];
        }
        if (n.type == ZN_CALL_PARENT) {
            d->type = ZN_CALL_FUNCTION;
            if (strlen(n.text) + sizeof "@parent/" > sizeof d->text) {
                z_graph_free(&r);
                return false;
            }
            memcpy(d->text, "@parent/", 8);
            memcpy(d->text + 8, n.text, strlen(n.text) + 1);
            bool found = false;
            for (int k = 0; k < base_count; k++)
                if (r.nodes[k].type == ZN_FUNCTION && !strcmp(r.nodes[k].text, d->text))
                    found = true;
            if (!found) {
                z_graph_free(&r);
                return false;
            }
        }
    }
    auto mapped = [&](int old) {
        for (int i = 0; i < l->node_count; i++)
            if (l->nodes[i].id == old)
                return ids[i];
        return -1;
    };
    for (int i = 0; i < l->link_count; i++) {
        auto &e = l->links[i];
        int from=e.from_parameter[0]?z_graph_parameter_pin(&r,z_graph_find_node(&r,mapped(e.from_node)),true,e.from_parameter):e.from_pin;
        int to=e.to_parameter[0]?z_graph_parameter_pin(&r,z_graph_find_node(&r,mapped(e.to_node)),false,e.to_parameter):e.to_pin;
        if (!z_graph_connect(&r, mapped(e.from_node), from, mapped(e.to_node), to)) {
            z_graph_free(&r);
            return false;
        }
    }
    snprintf(r.name, sizeof r.name, "%s", l->name);
    snprintf(r.path, sizeof r.path, "%s", l->path);
    r.parent[0] = 0;
    z_graph_free(out);
    *out = r;
    return true;
}
} // namespace
bool z_graph_resolve(const ZGraph *l, ZGraph *out) {
    if (!l || !out || l == out || l->node_count < 0 || l->node_count > Z_GRAPH_MAX_NODES || l->link_count < 0 ||
        l->link_count > 8192 || l->var_count < 0 || l->var_count > Z_GRAPH_MAX_VARS)
        return false;
    std::vector<std::string> stack;
    return resolve(l, out, stack);
}
