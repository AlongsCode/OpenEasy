#pragma once

#include <cstdint>
#include <edk.hpp>

extern "C" {
edk::abi::notify_ret_t EDK_WINAPI DeelxRegEx_ProcessNotifyLib(
    edk::abi::NotifyLib, edk::abi::notify_param_t, edk::abi::notify_param_t);
void EDK_CDECL DeelxRegEx_Reg_Create(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_Reg_Release(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_Create(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_MatchResult_Create(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_MatchResult_Release(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_Match(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_IsEmpty(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetStart(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetEnd(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetGroupStart(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetGroupEnd(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_MaxGroupNumber(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_MatchExact(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetNamedGroupNumber(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_CContext_PrepareMatch(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_Replace(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_ReleaseString(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetRegExText(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetResultText(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetSubExpCount(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetMatchText(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetSubMatchText(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_IsMatched(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_Search(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_SearchNext(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_SearchAll(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_CreateW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_MatchW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_SearchW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_SearchAllW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_ReplaceW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetRegExTextW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetResultTextW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetMatchTextW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetSubMatchTextW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_MatchExactW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_Test(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_TestW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_Split(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_SplitW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetAllMatchText(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_GetAllMatchTextW(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_CopyCreate_RegEx(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
void EDK_CDECL DeelxRegEx_CopyCreate_Result(edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*);
}

namespace deelx_test {

inline constexpr edk::abi::pfn_execute_cmd_t entries[] = {
    DeelxRegEx_Reg_Create,
    DeelxRegEx_Reg_Release,
    DeelxRegEx_Create,
    DeelxRegEx_MatchResult_Create,
    DeelxRegEx_MatchResult_Release,
    DeelxRegEx_Match,
    DeelxRegEx_IsEmpty,
    DeelxRegEx_GetStart,
    DeelxRegEx_GetEnd,
    DeelxRegEx_GetGroupStart,
    DeelxRegEx_GetGroupEnd,
    DeelxRegEx_MaxGroupNumber,
    DeelxRegEx_MatchExact,
    DeelxRegEx_GetNamedGroupNumber,
    DeelxRegEx_CContext_PrepareMatch,
    DeelxRegEx_Replace,
    DeelxRegEx_ReleaseString,
    DeelxRegEx_GetRegExText,
    DeelxRegEx_GetResultText,
    DeelxRegEx_GetSubExpCount,
    DeelxRegEx_GetMatchText,
    DeelxRegEx_GetSubMatchText,
    DeelxRegEx_IsMatched,
    DeelxRegEx_Search,
    DeelxRegEx_SearchNext,
    DeelxRegEx_SearchAll,
    DeelxRegEx_CreateW,
    DeelxRegEx_MatchW,
    DeelxRegEx_SearchW,
    DeelxRegEx_SearchAllW,
    DeelxRegEx_ReplaceW,
    DeelxRegEx_GetRegExTextW,
    DeelxRegEx_GetResultTextW,
    DeelxRegEx_GetMatchTextW,
    DeelxRegEx_GetSubMatchTextW,
    DeelxRegEx_MatchExactW,
    DeelxRegEx_Test,
    DeelxRegEx_TestW,
    DeelxRegEx_Split,
    DeelxRegEx_SplitW,
    DeelxRegEx_GetAllMatchText,
    DeelxRegEx_GetAllMatchTextW,
    DeelxRegEx_CopyCreate_RegEx,
    DeelxRegEx_CopyCreate_Result,
};

} // namespace deelx_test
