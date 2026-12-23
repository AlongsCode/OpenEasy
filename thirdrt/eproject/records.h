#pragma once

#include <edk.hpp>

int recordCount(int handle, std::string table, int parent);
int recordNumber(int handle, std::string table, int parent, int index, std::string field);
std::string recordText(int handle, std::string table, int parent, int index, std::string field);
edk::bytes recordData(int handle, std::string table, int parent, int index, std::string field);
bool updateProjectUnit(int handle, int form, int unit, int x, int y, int width, int height,
                       edk::bytes_view properties, bool updateProperties);
int addProjectUnit(int handle, int form, int library, int type, std::string name);
int addProjectForm(int handle, std::string name);
int addProjectLibrary(int handle, std::string file, std::string guid, std::string name, int major, int minor);
