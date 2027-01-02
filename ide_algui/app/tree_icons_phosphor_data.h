#pragma once

#include <cstddef>
#include <cstdint>

// EasyLens 程序树 Phosphor Icons (Regular) 32x32 暗/亮双套 PNG（单色，高分辨率缩放更清晰）
namespace easycore_ide::tree_icons_ph {

struct EmbeddedPng {
    const unsigned char* data;
    size_t size;
};

// ProgRoot Dark (666B)
extern const unsigned char kProgRootDark[666];
// ProgRoot Light (668B)
extern const unsigned char kProgRootLight[668];
// ProgAsmGroup Dark (596B)
extern const unsigned char kProgAsmGroupDark[596];
// ProgAsmGroup Light (604B)
extern const unsigned char kProgAsmGroupLight[604];
// ProgAsm Dark (614B)
extern const unsigned char kProgAsmDark[614];
// ProgAsm Light (603B)
extern const unsigned char kProgAsmLight[603];
// ProgClass Dark (824B)
extern const unsigned char kProgClassDark[824];
// ProgClass Light (824B)
extern const unsigned char kProgClassLight[824];
// ProgGlobal Dark (456B)
extern const unsigned char kProgGlobalDark[456];
// ProgGlobal Light (457B)
extern const unsigned char kProgGlobalLight[457];
// ProgDataType Dark (760B)
extern const unsigned char kProgDataTypeDark[760];
// ProgDataType Light (763B)
extern const unsigned char kProgDataTypeLight[763];
// ProgDll Dark (516B)
extern const unsigned char kProgDllDark[516];
// ProgDll Light (520B)
extern const unsigned char kProgDllLight[520];
// ProgFormGroup Dark (408B)
extern const unsigned char kProgFormGroupDark[408];
// ProgFormGroup Light (416B)
extern const unsigned char kProgFormGroupLight[416];
// ProgForm Dark (464B)
extern const unsigned char kProgFormDark[464];
// ProgForm Light (468B)
extern const unsigned char kProgFormLight[468];
// ProgConst Dark (484B)
extern const unsigned char kProgConstDark[484];
// ProgConst Light (489B)
extern const unsigned char kProgConstLight[489];
// ProgRes Dark (630B)
extern const unsigned char kProgResDark[630];
// ProgRes Light (633B)
extern const unsigned char kProgResLight[633];
// ProgModGroup Dark (666B)
extern const unsigned char kProgModGroupDark[666];
// ProgModGroup Light (674B)
extern const unsigned char kProgModGroupLight[674];
// ProgModItem Dark (839B)
extern const unsigned char kProgModItemDark[839];
// ProgModItem Light (843B)
extern const unsigned char kProgModItemLight[843];
// Folder Dark (427B)
extern const unsigned char kFolderDark[427];
// Folder Light (427B)
extern const unsigned char kFolderLight[427];
// FolderOpen Dark (572B)
extern const unsigned char kFolderOpenDark[572];
// FolderOpen Light (570B)
extern const unsigned char kFolderOpenLight[570];

} // namespace easycore_ide::tree_icons_ph
