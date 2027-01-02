#include "llvm/text_compare.hpp"
#include "llvm/ir_emitter.hpp"

namespace easyc::codegen::llvm_ir::detail {

void emitTextCompare(std::ostream &out, const config::TargetSpec &target) {
    if (!target.isWindows()) {
        // glibc/bionic/ohos already dispatch strcmp for the host CPU.
        out << R"IR(
define internal i32 @easy_text_compare(ptr %a, ptr %b) alwaysinline {
  %cmp = call i32 @strcmp(ptr %a, ptr %b)
  ret i32 %cmp
}
)IR";
        return;
    }
    // Win32 normally compiles with -mno-sse2 for x87 compatibility. Keep SIMD
    // local to the leaf function and cache PF_XMMI64_INSTRUCTIONS_AVAILABLE.
    if (target.isX86()) out << R"IR(
declare dllimport x86_stdcallcc i32 @IsProcessorFeaturePresent(i32)
@easy_have_sse2 = internal global i8 -1, align 1
)IR";
    out << R"IR(
define internal i32 @easy_text_compare(ptr %a, ptr %b) {
entry:
  %x = load i8, ptr %a, align 1
  %y = load i8, ptr %b, align 1
  %diff = icmp ne i8 %x, %y
  %nul = icmp eq i8 %x, 0
  %stop = or i1 %diff, %nul
  br i1 %stop, label %first, label %dispatch
first:
  %l = zext i8 %x to i32
  %r = zext i8 %y to i32
  %delta = sub i32 %l, %r
  ret i32 %delta
dispatch:
)IR";
    if (target.isX86()) out << R"IR(
  %cached = load atomic i8, ptr @easy_have_sse2 monotonic, align 1
  %unknown = icmp eq i8 %cached, -1
  br i1 %unknown, label %probe, label %choose
probe:
  %has = call x86_stdcallcc i32 @IsProcessorFeaturePresent(i32 10)
  %present = icmp ne i32 %has, 0
  %flag = zext i1 %present to i8
  store atomic i8 %flag, ptr @easy_have_sse2 monotonic, align 1
  br label %choose
choose:
  %value = phi i8 [ %cached, %dispatch ], [ %flag, %probe ]
  %supported = icmp ne i8 %value, 0
  br i1 %supported, label %simd, label %scalar
scalar:
  %fallback = call i32 @strcmp(ptr %a, ptr %b)
  ret i32 %fallback
simd:
)IR";
    out << R"IR(
  %result = call fastcc i32 @easy_compare_sse2(ptr %a, ptr %b)
  ret i32 %result
}

declare i16 @llvm.cttz.i16(i16, i1 immarg)
define internal fastcc i32 @easy_compare_sse2(ptr %a, ptr %b) noinline "target-features"="+sse,+sse2" {
entry:
  br label %page
page:
  %p = phi ptr [ %a, %entry ], [ %nextP, %advance ], [ %byteP, %skip ]
  %q = phi ptr [ %b, %entry ], [ %nextQ, %advance ], [ %byteQ, %skip ]
  ; Only the page offsets are needed, also on x64.
  %pa = ptrtoint ptr %p to i32
  %qa = ptrtoint ptr %q to i32
  %po = and i32 %pa, 4095
  %qo = and i32 %qa, 4095
  %later = icmp ugt i32 %po, %qo
  %offset = select i1 %later, i32 %po, i32 %qo
  %room = sub i32 4096, %offset
  %blocks = lshr i32 %room, 4
  %edge = icmp eq i32 %blocks, 0
  br i1 %edge, label %byte, label %vector
vector:
  %left = phi ptr [ %p, %page ], [ %nextP, %advance ]
  %right = phi ptr [ %q, %page ], [ %nextQ, %advance ]
  %count = phi i32 [ %blocks, %page ], [ %remaining, %advance ]
  ; A C string need only be valid through its NUL. Native loads stay within
  ; mapped pages without asserting a 16-byte object extent to LLVM.
  %x = call <16 x i8> asm sideeffect "movdqu ($1), $0", "=x,r,~{memory}"(ptr %left)
  %y = call <16 x i8> asm sideeffect "movdqu ($1), $0", "=x,r,~{memory}"(ptr %right)
  %diff = icmp ne <16 x i8> %x, %y
  %nul = icmp eq <16 x i8> %x, zeroinitializer
  %stop = or <16 x i1> %diff, %nul
  %mask = bitcast <16 x i1> %stop to i16
  %more = icmp eq i16 %mask, 0
  br i1 %more, label %advance, label %found
advance:
  %nextP = getelementptr i8, ptr %left, i32 16
  %nextQ = getelementptr i8, ptr %right, i32 16
  %remaining = sub i32 %count, 1
  %done = icmp eq i32 %remaining, 0
  br i1 %done, label %page, label %vector
found:
  %lane = call i16 @llvm.cttz.i16(i16 %mask, i1 true)
  %i = zext i16 %lane to i32
  %lp = getelementptr i8, ptr %left, i32 %i
  %rp = getelementptr i8, ptr %right, i32 %i
  br label %byte
byte:
  %l = phi ptr [ %p, %page ], [ %lp, %found ]
  %r = phi ptr [ %q, %page ], [ %rp, %found ]
  %u = load i8, ptr %l, align 1
  %v = load i8, ptr %r, align 1
  %unequal = icmp ne i8 %u, %v
  %end = icmp eq i8 %u, 0
  %finish = or i1 %unequal, %end
  br i1 %finish, label %return, label %skip
skip:
  %byteP = getelementptr i8, ptr %l, i32 1
  %byteQ = getelementptr i8, ptr %r, i32 1
  br label %page
return:
  %lhs = zext i8 %u to i32
  %rhs = zext i8 %v to i32
  %delta = sub i32 %lhs, %rhs
  ret i32 %delta
}
)IR";
}

} // namespace easyc::codegen::llvm_ir::detail
