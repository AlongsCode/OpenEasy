#include <edk/bytes.hpp>
/* 4D8BD9 lexical/precedence pipeline; 4DDE62/4DF92A bytecode emission.
 * Input and symbol names are original ANSI/GBK bytes. No Unicode conversion.
 * Unported resolver branches return failure and retain pending source bytes.
 */
#ifndef ECLONE_ECODE_COMPILE_H
#define ECLONE_ECODE_COMPILE_H
#include <string>
#include <vector>
using ECodePYToBool = int (__stdcall *)(int, const char *, int *, int);
struct ECodeCompileToken {
    unsigned short kind;
    std::string text;
    ECodeCompileToken(unsigned short k = 0, const std::string &s = "") : kind(k), text(s) {}
};
struct ECodeCompileCall {
    unsigned int command;
    unsigned short library, state;
    int argumentCount;
    unsigned int resultType, ownerAssembly;
    unsigned short syntaxKey, flags;
    std::vector<edk::bytes > defaults;
    ECodeCompileCall()
        : command(0), library(0), state(0), argumentCount(-1), resultType(0), ownerAssembly(0),
          syntaxKey(0), flags(0) {}
};
struct ECodeCompileReference {
    edk::bytes operand;
    unsigned int id, type, encodedOwnerType;
    int ownerOnly;
    ECodeCompileReference() : id(0), type(0), encodedOwnerType(0), ownerOnly(0) {}
};
typedef int (*ECodeCompileFindReference)(void *, const char *, ECodeCompileReference &);
typedef int (*ECodeCompileFindMember)(void *, unsigned int, const char *, ECodeCompileReference &);
typedef int (*ECodeCompileFindMemberCall)(void *, unsigned int, const char *, ECodeCompileCall &);
typedef int (*ECodeCompileFindCommand)(void *, unsigned short, unsigned int, ECodeCompileCall &);
/* kind 9: variable operand, 4: handler reference, 6: constant operand.
 * Callback:1 serialized operand,0 miss,-1 cancelled,<=-2 negative diagnostic.
 * IDs come from declarations/SDK records, never display-text-derived IDs. */
typedef int (*ECodeCompileResolve)(void *, int, const char *, edk::bytes &);
typedef int (*ECodeCompileFindCall)(void *, const char *, int, ECodeCompileCall &);
typedef int (*ECodeCompileDeclareReference)(void *, const char *, int, ECodeCompileReference &);
struct ECodeCompileEnvironment {
    void *context;
    ECodeCompileFindCall findCall;
    ECodeCompileResolve resolve;
    ECodeCompileFindReference findReference;
    ECodeCompileFindMember findMember;
    ECodeCompileFindMemberCall findMemberCall;
    ECodeCompileFindCommand findCommand;
    ECodeCompileDeclareReference declareReference;
    std::vector<std::string> *errorArguments;
    ECodePYToBool booleanParser;
    int booleanStyle, defaultPrefix;
    ECodeCompileEnvironment()
        : context(0), findCall(0), resolve(0), findReference(0), findMember(0), findMemberCall(0),
          findCommand(0), declareReference(0), errorArguments(0), booleanParser(0), booleanStyle(1),
          defaultPrefix(59) {}
};
int ECodeCompileStatement(const char *source, unsigned short oldFlags,
                          const ECodeCompileEnvironment &env, edk::bytes &out,
                          int &error, const std::vector<std::string> *sourceLiterals = nullptr,
                          const std::string *sourceComment = nullptr);
#endif
