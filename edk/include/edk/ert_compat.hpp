#pragma once

#include "runtime_identity.hpp"

namespace edk::runtime {

// These bundled extensions use the shared EDK ABI but still declare the host
// version of their original release. A new library or version must declare
// its own ERT requirement. This table never selects a runtime or changes slots.
inline bool ert_compatible_extension(std::string_view guid, int major, int minor,
                                     int required_major, int required_minor) noexcept {
    struct Release {
        std::string_view guid;
        int major, minor, required_major, required_minor;
    };
    static constexpr Release releases[] = {
        {"42305932-06e6-47a5-ac79-8bdcdc58df61", 2, 0, 6, 0}, // BmpOperate
        {"32f502732d7a44809082f855618d6bd4", 2, 0, 3, 7}, // btdownload
        {"18c0788e-59ae-4112-b452-6bf0c1b727fb", 2, 0, 6, 0}, // CnCalendar
        {"63aa4bea120c4dabad567115556de054", 2, 0, 6, 0}, // cncnv
        {"e5e6a8e356a843bd94609ddd678bd6d8", 2, 2, 6, 0}, // CodeStyleEdit
        {"a068799b-7551-46b9-8ca8-eef8357afea4", 2, 0, 6, 0}, // commobj
        {"1e86aa0150514527bb567cd22f3733c8", 2, 0, 6, 0}, // console
        {"6ce139eaf3484af3ae10e402bb263ab8", 2, 3, 6, 0}, // DeelxRegEx
        {"80cf4a6b3e09425ba57935a3a0e4c473", 3, 1, 6, 0}, // downlib
        {"4bb4003860154917bc7d8230bf4fa58a", 2, 0, 6, 0}, // dp1
        {"f7fc1ae45c5c4758af03ef19f18a395d", 3, 1, 6, 0}, // eAPI
        {"306aa9e31b5940399723021a0d782077", 2, 3, 6, 0}, // eCalc
        {"7b68736e818e41c5a28b0ae4d43c128c", 2, 2, 6, 0}, // eCompress
        {"46e94341933a462383a4de26b146322c", 2, 7, 6, 0}, // eDB
        {"81690053a86045bf9e362f5de0bc4095", 2, 0, 6, 0}, // EdirectX
        {"9da96bf9cebd45c5bfcf94cbe61671f5", 2, 0, 6, 0}, // edroptarget
        {"f86ec5989e044d42bc98c692c0b54727", 3, 0, 3, 7}, // eExcel2000
        {"8fa3aa46276847db8f28e57e7fb97b7f", 2, 0, 6, 0}, // eImgConverter
        {"fc8d8b0c3b5a44e78572b3fed401e9ca", 2, 0, 3, 8}, // EInterProcess
        {"23a4e57ba5304de090d70c8962302c3b", 2, 0, 6, 0}, // ELogoPanel
        {"824f144b108a4bcbb966f45670d42a00", 3, 0, 6, 0}, // eMMedia
        {"39a8bfa9aff74dc9ac2c9ed581fb0510", 3, 0, 3, 7}, // ePPT2000
        {"0166c2b421554aae940e6f74d9eeae99", 2, 0, 3, 7}, // ERawSock
        {"4aa6f3ade9264fbe8b618a1fcd60364f", 2, 0, 6, 0}, // ESpeechEngine
        {"931a3d5bc194493f97a2830fe4d7a32d", 2, 0, 3, 7}, // ESSLayer
        {"5f99c1642a2f4e03850721b4f5d7c3f8", 2, 0, 6, 0}, // EThread
        {"730fa7b73aab409a8554f9553cf2dd87", 2, 0, 6, 0}, // EVectorAFrame
        {"f4252f5eb88342579b4e216fc410e5d7", 2, 0, 6, 0}, // ewizard
        {"f30a56a231354a4a81ab13b54ef21665", 3, 0, 3, 7}, // eWord2000
        {"be2297b7415349c8a55bc9dfeb6dd11a", 2, 2, 6, 0}, // EXMLParser
        {"a36cfd538657479ebd7c0d287bbb3d95", 2, 1, 6, 0}, // Exmlrpc
        {"a00037c3-c1f8-4ae7-a724-475b2314045e", 2, 0, 6, 0}, // Figures
        {"5014d8fa6dca40b68fa626d8183666eb", 2, 2, 6, 0}, // HtmlView
        {"a0005538-9391-4dd9-b4d6-8eb7b9360f08", 2, 0, 6, 0}, // iconv
        {"af6ad80aa4244a59afb3d83ecf5173cc", 2, 0, 6, 0}, // iext2
        {"b6f7542f-b8fe-46a8-9605-98856a687097", 3, 1, 6, 0}, // iext3
        {"e5000198-4471-40e2-92bc-d0ba075bdbb2", 2, 0, 6, 0}, // iext5
        {"e60056ea-07a8-4bf5-b6f0-df05de6fae1f", 2, 0, 6, 0}, // iext6
        {"707ca37322474f6ca841f0e224f4b620", 3, 0, 6, 0}, // internet
        {"03085be0-bb7a-4caf-a49a-5a0d6ba8b3e2", 1, 0, 6, 0}, // jedi
        {"7f54b9ce8887428dba9ceeb94cef4c72", 3, 0, 6, 0}, // mysql
        {"f05d3e4ce9e84d0f82332d62baf6447f", 2, 0, 6, 0}, // OPenGL
        {"6639134e82344637a71ab1d6b70c2051", 2, 0, 6, 0}, // pop3
        {"684944cb04624eb7bd5412a519421d34", 2, 0, 6, 0}, // RegEx
        {"edf19861dc454d15ba0b9e3ff9ca4f57", 2, 0, 6, 0}, // script
        {"52f260023059454187af826a3c07af2a", 3, 0, 6, 0}, // shell
        {"da19ac3add2f4121aad84ac5fbcafc71", 3, 0, 6, 0}, // shellEx
        {"a6b983789f624b2cbdfd7d671249c097", 2, 0, 6, 0}, // sock
        {"a512548e76954b6e92c21055517615b0", 3, 1, 6, 0}, // spec
        {"e5d631fe-e3c9-4eb3-a687-c89598fe6691", 2, 1, 6, 0}, // sqlite3
        {"064f904f7e3042c7ab1f506c05ba5a11", 2, 0, 6, 0}, // twain
        {"6793b367-79d9-43f3-88b7-5eb6cf04b618", 1, 0, 6, 0}, // vclbase
        {"1f356293dd5846469639b8145ebec9fe", 3, 0, 6, 0}, // WNet
        {"c8dc5e2d48db4967b7fddb6e6816e454", 2, 0, 6, 0}, // xplib
    };
    for (const auto& item : releases)
        if (major == item.major && minor == item.minor && required_major == item.required_major &&
            required_minor == item.required_minor && same_id(guid, item.guid)) return true;
    // Classic EasyLanguage 2.x-5.x third-party FNEs (e.g. ExuiKrnln, e2ee) declare
    // m_nRqSysKrnlLibMajorVer in 2..5 against legacy krnln; ERT + boundary transcoding
    // implements that binary ABI on Windows. Keep 6.x+ gated on the explicit table above.
    if (from_guid(guid) == CoreKind::Unknown && required_major >= 2 && required_major <= 5 &&
        required_minor >= 0)
        return true;
    return false;
}

} // namespace edk::runtime
