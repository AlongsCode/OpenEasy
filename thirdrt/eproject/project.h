#pragma once

#include <string>

namespace eobjparse {
struct Project;
namespace archive { struct Archive; }
}

eobjparse::Project* find_project(int handle);
const eobjparse::archive::Archive& project_snapshot(int handle);
void project_changed(int handle);
void project_error(std::string message);

int openProject(std::string path);
void closeProject(int handle);
bool saveProject(int handle, std::string path);
std::string lastProjectError();
int projectHeader(std::string field);

std::string assemblySource(int handle, int index, std::string dir);
bool updateSource(int handle, int index, std::string source, std::string dir);
