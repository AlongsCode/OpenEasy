extern "C" a::notify_ret_t DeelxRegEx_ProcessNotifyLib(a::NotifyLib,a::notify_param_t,a::notify_param_t);
extern "C" void DeelxRegEx_Reg_Create(V*,int,V*);
extern "C" void DeelxRegEx_Reg_Release(V*,int,V*);
extern "C" void DeelxRegEx_Create(V*,int,V*);
extern "C" void DeelxRegEx_MatchResult_Create(V*,int,V*);
extern "C" void DeelxRegEx_MatchResult_Release(V*,int,V*);
extern "C" void DeelxRegEx_Match(V*,int,V*);
extern "C" void DeelxRegEx_IsEmpty(V*,int,V*);
extern "C" void DeelxRegEx_GetStart(V*,int,V*);
extern "C" void DeelxRegEx_GetEnd(V*,int,V*);
extern "C" void DeelxRegEx_GetGroupStart(V*,int,V*);
extern "C" void DeelxRegEx_GetGroupEnd(V*,int,V*);
extern "C" void DeelxRegEx_MaxGroupNumber(V*,int,V*);
extern "C" void DeelxRegEx_MatchExact(V*,int,V*);
extern "C" void DeelxRegEx_GetNamedGroupNumber(V*,int,V*);
extern "C" void DeelxRegEx_CContext_PrepareMatch(V*,int,V*);
extern "C" void DeelxRegEx_Replace(V*,int,V*);
extern "C" void DeelxRegEx_ReleaseString(V*,int,V*);
extern "C" void DeelxRegEx_GetRegExText(V*,int,V*);
extern "C" void DeelxRegEx_GetResultText(V*,int,V*);
extern "C" void DeelxRegEx_GetSubExpCount(V*,int,V*);
extern "C" void DeelxRegEx_GetMatchText(V*,int,V*);
extern "C" void DeelxRegEx_GetSubMatchText(V*,int,V*);
extern "C" void DeelxRegEx_IsMatched(V*,int,V*);
extern "C" void DeelxRegEx_Search(V*,int,V*);
extern "C" void DeelxRegEx_SearchNext(V*,int,V*);
extern "C" void DeelxRegEx_SearchAll(V*,int,V*);
extern "C" void DeelxRegEx_CreateW(V*,int,V*);
extern "C" void DeelxRegEx_MatchW(V*,int,V*);
extern "C" void DeelxRegEx_SearchW(V*,int,V*);
extern "C" void DeelxRegEx_SearchAllW(V*,int,V*);
extern "C" void DeelxRegEx_ReplaceW(V*,int,V*);
extern "C" void DeelxRegEx_GetRegExTextW(V*,int,V*);
extern "C" void DeelxRegEx_GetResultTextW(V*,int,V*);
extern "C" void DeelxRegEx_GetMatchTextW(V*,int,V*);
extern "C" void DeelxRegEx_GetSubMatchTextW(V*,int,V*);
extern "C" void DeelxRegEx_MatchExactW(V*,int,V*);
extern "C" void DeelxRegEx_Test(V*,int,V*);
extern "C" void DeelxRegEx_TestW(V*,int,V*);
extern "C" void DeelxRegEx_Split(V*,int,V*);
extern "C" void DeelxRegEx_SplitW(V*,int,V*);
extern "C" void DeelxRegEx_GetAllMatchText(V*,int,V*);
extern "C" void DeelxRegEx_GetAllMatchTextW(V*,int,V*);
extern "C" void DeelxRegEx_CopyCreate_RegEx(V*,int,V*);
extern "C" void DeelxRegEx_CopyCreate_Result(V*,int,V*);
a::pfn_execute_cmd_t entries[]={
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
    DeelxRegEx_CopyCreate_Result
};
