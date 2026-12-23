#pragma once

// Display names only. Install folder, registry keys and project formats stay stable.
#define OE_SUITE "OpenEasy"
#define OE_SUITE_EN "OpenEasy"
#define OE_VERSION "0.0.22"
#define OE_VERSION_LABEL "Beta " OE_VERSION
#define OE_INSTALL_DIR_W L"EasyMaxCore"
#define OE_IDE "易镜"
#define OE_IDE_EN "EasyLens"
#define OE_IDE_EXE "EasyLens.exe"
#define OE_PRODUCT OE_SUITE " · " OE_IDE
#define OE_WIDE_LITERAL_(text) L##text
#define OE_WIDE_LITERAL(text) OE_WIDE_LITERAL_(text)
#define OE_IDE_W OE_WIDE_LITERAL(OE_IDE)
#define OE_SUITE_W OE_WIDE_LITERAL(OE_SUITE)
#define OE_SUITE_EN_W OE_WIDE_LITERAL(OE_SUITE_EN)
#define OE_IDE_EN_W OE_WIDE_LITERAL(OE_IDE_EN)
#define OE_IDE_EXE_W OE_WIDE_LITERAL(OE_IDE_EXE)
#define OE_PRODUCT_W OE_SUITE_W L" · " OE_IDE_W
