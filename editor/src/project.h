// Project files, recent project list and the launcher (hub) window.
#pragma once

#include <string>
#include <vector>

struct ProjectInfo {
    std::string name;
    std::string path;       // project root directory
    std::string template_id;   // "empty" | "sandbox"
};

struct RecentProject { std::string path; std::string name; long long last_opened = 0; };

bool project_read(const std::string &dir, ProjectInfo &out);        // reads <dir>/*.zproject (or legacy Assets/ folder)
bool project_create(const std::string &parent_dir, const std::string &name, const std::string &template_id,
                    std::string &error, std::string &out_path);
std::vector<RecentProject> recent_projects();
void recent_projects_add(const ProjectInfo &p);
void recent_projects_remove(const std::string &path);
std::string default_projects_dir();

// Shows the launcher. Returns true and fills `chosen` when the user opened/created a project.
bool run_hub(const std::string &exe_dir, ProjectInfo &chosen);
