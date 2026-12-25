#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Apply the post-lift GNIEA4 native kernel optimizations onto freshly lifted source/.

Run automatically by build.py right after Nimbus Lifter emits source/ from the user's
own legally dumped GameCube USA (GNIEA4) disc. Idempotent: skips files already patched.

What this applies (see RESULTS.md for full benchmarks & equivalence proof):
  - Adds funcs/tmnt2_loop.h, funcs/tmnt2_os.h, funcs/tmnt2_ps.h, funcs/tmnt2_rest.h
  - Enables NIMBUS_OWN_DRAWS and scope-exit lift in nimbus_hand_gx.h (direct shadow draw headers 8029EF88, 802A0008)
  - Splits hot/cold paths in direct.c (sagas_dispatch)
  - Inlines nimbus_ppc_mftb and ppc_fctiw via funcs/sagas_dc.h
  - Wires 3 leaf call thunks in funcs/sagas_dc_thunks.c (801DF9F4, 801DFA1C, 801E3644)
  - Fast-path kernels: byte copy (800054F4), getter wrapper (80104240), reset/DVD poll loop
    (801D6F44, 801D7818), OS interrupt/timebase/reset/DVD helpers (801DF9F4, 801DFA1C,
    801E1260, 801E3644, 801E3664, 801E7500), sound reverb (801F2420), 26 GPR save/restore
    helpers (8020B08C..BC, 8020B0D8..108), movie IDCT / block writers (80222BB8, 8022E914,
    8022ED0C), CRI Sofdec YCbCr->RGBA8 tile kernel (80257B48), and matrix point transform (802761C8)
  - Recomputes source/SOURCE-SHA256SUMS if present
"""
from __future__ import annotations

import hashlib
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
KERNELS = HERE / "kernels"

GPR_SPECS = [
    ("8020B08C", 14, 0), ("8020B090", 15, 0), ("8020B094", 16, 0), ("8020B098", 17, 0),
    ("8020B09C", 18, 0), ("8020B0A0", 19, 0), ("8020B0A4", 20, 0), ("8020B0A8", 21, 0),
    ("8020B0AC", 22, 0), ("8020B0B0", 23, 0), ("8020B0B4", 24, 0), ("8020B0B8", 25, 0),
    ("8020B0BC", 26, 0),
    ("8020B0D8", 14, 1), ("8020B0DC", 15, 1), ("8020B0E0", 16, 1), ("8020B0E4", 17, 1),
    ("8020B0E8", 18, 1), ("8020B0EC", 19, 1), ("8020B0F0", 20, 1), ("8020B0F4", 21, 1),
    ("8020B0F8", 22, 1), ("8020B0FC", 23, 1), ("8020B100", 24, 1), ("8020B104", 25, 1),
    ("8020B108", 26, 1),
]


def _read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def _write(path: Path, text: str) -> None:
    path.write_text(text, encoding="utf-8")


def _read_inc(name: str) -> str:
    txt = _read(KERNELS / name)
    if txt.startswith("/* SPDX-License-Identifier:"):
        txt = txt.split("\n", 1)[1]
    return txt


def _replace_once(text: str, old: str, new: str, label: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(f"{label}: expected 1 occurrence of anchor, found {count}")
    return text.replace(old, new, 1)


def _patch_nimbus_hand_gx(src: Path) -> None:
    p = src / "nimbus_hand_gx.h"
    txt = _read(p)
    top = "#define NIMBUS_OWN_DRAWS 1  /* GNIEA4: the game has a GXBegin and also writes draw headers itself (8029EF88, 802A0008) */\n"
    if top not in txt:
        txt = top + txt
    exit_blk = (
        "#ifdef NIMBUS_OWN_DRAWS\n"
        "  /* GNIEA4: a complete GXBegin draw may have the game's own draws behind it (8029EF88, 802A0008). It leaves here, so that\n"
        "     they are decoded with it: outside every scope they could only go on as raw bytes, which the renderer drops. */\n"
        "  if (__builtin_expect(nimbus_gx_draw_open != 0u, 0) && nimbus_gx_lift) nimbus_gx_lift(2);\n"
        "#endif\n"
    )
    if "GNIEA4: a complete GXBegin" not in txt:
        txt = _replace_once(txt, "  (*d)--;\n", "  (*d)--;\n" + exit_blk, "nimbus_hand_gx.h scope exit")
    _write(p, txt)


def _patch_direct_c(src: Path) -> None:
    p = src / "direct.c"
    txt = _read(p)
    if "sd_dispatch_general" in txt:
        return
    anchor = "int sagas_dispatch(CPUState* ctx, u32 address);\nint sagas_dispatch(CPUState* ctx, u32 address) {"
    idx = txt.find(anchor)
    if idx < 0:
        raise RuntimeError("direct.c: sagas_dispatch anchor not found")
    _write(p, txt[:idx] + _read_inc("direct_dispatch.inc"))


def _patch_sagas_dc_h(src: Path) -> None:
    p = src / "funcs/sagas_dc.h"
    txt = _read(p)
    if 'include "tmnt2_os.h"' in txt:
        return
    tail = (
        "/* GNIEA4 kernels: time base reads of the code compiled after this header go through the inline form in tmnt2_os.h\n"
        "   (the runtime in cpu/ is not edited: the app may overwrite it). Its hardware-register read inlines\n"
        "   (tmnt2_mem_read32, tmnt2_ppc_mem_read32_slow) are not mapped here: a function that wants them calls them by name. */\n"
        '#include "tmnt2_os.h"\n'
        "#define nimbus_ppc_mftb tmnt2_ppc_mftb\n"
        '#if __has_include("tmnt2_rest.h")\n'
        '#include "tmnt2_rest.h"\n'
        "#endif\n\n"
        "#endif\n"
    )
    end_idx = txt.rfind("#endif")
    if end_idx < 0:
        raise RuntimeError("funcs/sagas_dc.h: closing #endif not found")
    _write(p, txt[:end_idx] + tail)


def _patch_sagas_dc_thunks(src: Path) -> None:
    p = src / "funcs/sagas_dc_thunks.c"
    txt = _read(p)
    if '#include "sagas_dc.h"' not in txt:
        txt = '#include "../generated.h"\n#include "sagas_dc.h"\n' + txt
    for addr in ("801DF9F4", "801DFA1C", "801E3644"):
        old = f"return sagas_dct_gen(ctx, 0x{addr}u, func_{addr}, ret, &s);"
        new = f"return tmnt2_dct_{addr}(ctx, ret, &s, func_{addr});"
        if new not in txt:
            txt = _replace_once(txt, old, new, f"sagas_dc_thunks.c {addr}")
    _write(p, txt)


def _patch_func_800054F4(src: Path) -> None:
    p = src / "funcs/func_800054F4.c"
    txt = _read(p)
    if "loop_8000550C_block" in txt:
        return
    txt = _replace_once(
        txt,
        "static void loop_8000550C(CPUState* ctx) {",
        "static __attribute__((noinline)) void loop_8000550C_orig(CPUState* ctx) {",
        "func_800054F4.c 550C",
    )
    txt = _replace_once(
        txt,
        "\nstatic void loop_80005530(CPUState* ctx) {",
        _read_inc("func_800054F4_fwd.inc") + "static __attribute__((noinline)) void loop_80005530_orig(CPUState* ctx) {",
        "func_800054F4.c 5530",
    )
    txt = _replace_once(
        txt,
        "\nstatic __attribute__((noinline, cold)) void func_800054F4_orig(CPUState* ctx) {",
        _read_inc("func_800054F4_bwd.inc") + "static __attribute__((noinline, cold)) void func_800054F4_orig(CPUState* ctx) {",
        "func_800054F4.c orig",
    )
    _write(p, txt)


def _patch_func_80104240(src: Path) -> None:
    p = src / "funcs/func_80104240.c"
    txt = _read(p)
    if "func_80104240_gen" in txt:
        return
    txt = _replace_once(
        txt,
        '#if defined(__GNUC__) && !defined(__clang__)\n__attribute__((optimize("no-tree-slp-vectorize")))\n#endif\nvoid func_80104240(CPUState* ctx) {',
        "static __attribute__((noinline, cold)) void func_80104240_gen(CPUState* ctx) {",
        "func_80104240.c header",
    )
    _write(p, txt + _read_inc("func_80104240.inc"))


def _patch_func_801D7818(src: Path) -> None:
    p = src / "funcs/func_801D7818.c"
    txt = _read(p)
    if '#include "tmnt2_loop.h"' in txt:
        return
    txt = _replace_once(txt, '#include "sagas_dc.h"\n', '#include "sagas_dc.h"\n#include "tmnt2_loop.h"\n', "func_801D7818.c inc")
    anchor = "void func_801D7818(CPUState* ctx) {"
    idx = txt.find(anchor)
    if idx < 0:
        raise RuntimeError("func_801D7818.c: anchor not found")
    _write(p, txt[:idx] + _read_inc("func_801D7818.inc"))


def _patch_replace_wrapper_body(src: Path, fname: str, anchor: str, replacement: str) -> None:
    p = src / "funcs" / fname
    txt = _read(p)
    if replacement.strip() in txt:
        return
    idx = txt.find(anchor)
    if idx < 0:
        raise RuntimeError(f"{fname}: anchor not found")
    _write(p, txt[:idx] + replacement)


def _patch_append_wrapper(
    src: Path,
    fname: str,
    old_sig: str,
    new_sig: str,
    inc_name: str,
    extra_decl: tuple[str, str] | None = None,
    strip_tail_blank: bool = False,
) -> None:
    p = src / "funcs" / fname
    txt = _read(p)
    if new_sig in txt:
        return
    if extra_decl is not None:
        txt = _replace_once(txt, extra_decl[0], extra_decl[1], f"{fname} decl")
    txt = _replace_once(txt, old_sig, new_sig, f"{fname} sig")
    if strip_tail_blank and txt.endswith("\n\n"):
        txt = txt[:-1]
    _write(p, txt + _read_inc(inc_name))


def _patch_func_801F2420(src: Path) -> None:
    p = src / "funcs/func_801F2420.c"
    txt = _read(p)
    if "tmnt2_reverb" in txt:
        return
    txt = _replace_once(txt, '#include "sagas_dc.h"\n', '#include "sagas_dc.h"\n#include "tmnt2_ps.h"\n', "func_801F2420.c inc")
    sig = "\nvoid func_801F2420(CPUState* ctx) {"
    if txt.count(sig) != 1:
        raise RuntimeError("func_801F2420.c: signature anchor not found")
    j = txt.index(sig) + 1
    txt = txt[:j] + _read_inc("reverb.inc") + txt[j:]
    j = txt.index(sig)
    lbl = "label_801F256C:\n"
    if txt.count("\n" + lbl, j) != 1:
        raise RuntimeError("func_801F2420.c: label_801F256C anchor not found")
    k = txt.index("\n" + lbl, j) + 1
    m_flush = re.search(r"if \(!ppc_fp_available_inline\(ctx, 0x801F256Cu\)\) \{ (.*?) \{ ctx->downcount = r_DC; return; \} \}", txt[k:])
    m_back = re.search(r"case 0x801F256Cu: \{ (.*?) goto label_801F256C; \}", txt[j:])
    if not m_flush or not m_back:
        raise RuntimeError("func_801F2420.c: flush/back register sync not found")
    flush, back = m_flush.group(1), m_back.group(1)
    hook = (
        "#ifdef TMNT2_PS\n"
        "    if (r_CTR >= 2u) {\n"
        f"        {flush} ctx->downcount = r_DC;\n"
        "        const int k = tmnt2_reverb(ctx);\n"
        "        if (k == T1P_LEFT) return;\n"
        f"        r_DC = ctx->downcount; {back}\n"
        "    }\n"
        "#endif\n"
    )
    txt = txt[:k + len(lbl)] + hook + txt[k + len(lbl):]
    _write(p, txt)


def _patch_func_80222BB8(src: Path) -> None:
    p = src / "funcs/func_80222BB8.c"
    txt = _read(p)
    if "tmnt2_idct" in txt:
        return
    txt = _replace_once(txt, '#include "sagas_dc.h"\n', '#include "sagas_dc.h"\n#include "tmnt2_ps.h"\n', "func_80222BB8.c inc")
    txt = _replace_once(txt, "void func_80222BB8(CPUState* ctx) {", _read_inc("idct_def.inc") + "void func_80222BB8(CPUState* ctx) {", "func_80222BB8.c def")
    txt = _replace_once(
        txt,
        "label_80222CF0:\n    r_DC -= 4;\n    // 80222CF0:",
        "label_80222CF0:\n" + _read_inc("idct_call.inc") + "    r_DC -= 4;\n    // 80222CF0:",
        "func_80222BB8.c call",
    )
    _write(p, txt)


def _patch_blocks_writer(src: Path, addr: str, inc_name: str, helper: str) -> None:
    p = src / f"funcs/func_{addr}.c"
    txt = _read(p)
    if f"func_{addr}_lifted" in txt:
        return
    txt = _replace_once(txt, '#include "sagas_dc.h"\n', '#include "sagas_dc.h"\n#include "tmnt2_ps.h"\n', f"func_{addr}.c inc")
    txt = _replace_once(
        txt,
        f"void func_{addr}(CPUState* ctx) {{",
        _read_inc(inc_name) + f"static __attribute__((noinline)) void func_{addr}_lifted(CPUState* ctx) {{",
        f"func_{addr}.c sig",
    )
    wrapper = (
        f"void func_{addr}(CPUState* ctx) {{\n"
        f"#ifdef TMNT2_PS\n"
        f"    if (__builtin_expect(sagas_fp_fast, 1) && ctx->pc == 0x{addr}u && {helper}(ctx)) return;\n"
        f"#endif\n"
        f"    func_{addr}_lifted(ctx);\n"
        f"}}\n"
    )
    _write(p, txt + wrapper)


def _patch_func_80257B48(src: Path) -> None:
    p = src / "funcs/func_80257B48.c"
    txt = _read(p)
    if "tmnt2_yuv_run" in txt:
        return
    txt = _replace_once(
        txt,
        "\nstatic __attribute__((noinline, cold)) void func_80257B48_orig(CPUState* ctx) {",
        _read_inc("func_80257B48_yuv.inc") + "static __attribute__((noinline, cold)) void func_80257B48_orig(CPUState* ctx) {",
        "func_80257B48.c def",
    )
    txt = _replace_once(
        txt,
        "label_80257C94:\n    ctx->pc = 0x80257C94u;",
        "label_80257C94:\n"
        "    {\n"
        "        const int k = tmnt2_yuv_run(ctx);\n"
        "        if (k == TMNT2_YUV_LEFT) return;\n"
        "        if (k == TMNT2_YUV_ROW_END) goto label_80257FB0;\n"
        "    }\n"
        "    ctx->pc = 0x80257C94u;",
        "func_80257B48.c orig hook",
    )
    txt = _replace_once(
        txt,
        "label_80257C94:\n    r_DC -= 207;",
        "label_80257C94:\n"
        "    {\n"
        "        ctx->gpr[5] = r_G5; ctx->gpr[6] = r_G6; ctx->gpr[7] = r_G7; ctx->gpr[9] = r_G9; ctx->gpr[11] = r_G11;\n"
        "        ctx->gpr[26] = r_G26; ctx->gpr[27] = r_G27; ctx->gpr[28] = r_G28; ctx->gpr[29] = r_G29;\n"
        "        ctx->gpr[30] = r_G30; ctx->gpr[31] = r_G31;\n"
        "        const s64 entry_dc = ctx->downcount;   /* this body keeps the count in r_DC until it leaves */\n"
        "        ctx->downcount = r_DC;\n"
        "        const int k = tmnt2_yuv_run(ctx);\n"
        "        if (k == TMNT2_YUV_LEFT) return;\n"
        "        r_DC = ctx->downcount;\n"
        "        ctx->downcount = entry_dc;\n"
        "        r_G18 = ctx->gpr[18]; r_G19 = ctx->gpr[19]; r_G26 = ctx->gpr[26]; r_G27 = ctx->gpr[27];\n"
        "        r_G28 = ctx->gpr[28]; r_G30 = ctx->gpr[30]; r_G31 = ctx->gpr[31];\n"
        "        if (k == TMNT2_YUV_ROW_END) { r_CTR = ctx->ctr; goto label_yuv_row_end; }\n"
        "    }\n"
        "    r_DC -= 207;",
        "func_80257B48.c fast hook",
    )
    txt = _replace_once(
        txt,
        "\n    ctx->ctr = r_CTR; ctx->gpr[18] = r_G18; ctx->gpr[19] = r_G19; ctx->gpr[26] = r_G26; ctx->gpr[27] = r_G27; r_CR = ctx->cr;",
        "\nlabel_yuv_row_end:\n    ctx->ctr = r_CTR; ctx->gpr[18] = r_G18; ctx->gpr[19] = r_G19; ctx->gpr[26] = r_G26; ctx->gpr[27] = r_G27; r_CR = ctx->cr;",
        "func_80257B48.c row end",
    )
    _write(p, txt)


def _patch_func_802761C8(src: Path) -> None:
    p = src / "funcs/func_802761C8.c"
    txt = _read(p)
    if "func_802761C8_lifted" in txt:
        return
    txt = _replace_once(txt, '#include "sagas_dc.h"\n', '#include "sagas_dc.h"\n#include "tmnt2_ps.h"\n', "func_802761C8.c inc")
    txt = _replace_once(txt, "void func_802761C8(CPUState* ctx) {", "static __attribute__((noinline)) void func_802761C8_lifted(CPUState* ctx) {", "func_802761C8.c sig")
    wrapper = (
        "void func_802761C8(CPUState* ctx) {\n"
        "#ifdef TMNT2_PS\n"
        "    if (__builtin_expect(sagas_fp_fast, 1) && (ctx->pc == 0x802761C8u || ctx->pc == 0x802761F8u) && tmnt2_points(ctx) == T1P_LEFT) return;\n"
        "#endif\n"
        "    func_802761C8_lifted(ctx);\n"
        "}\n"
    )
    _write(p, txt + wrapper)


def _patch_gpr_helpers(src: Path) -> list[str]:
    touched = []
    for addr, first, restore in GPR_SPECS:
        rel = f"funcs/func_{addr}.c"
        p = src / rel
        txt = _read(p)
        if f"TMNT2_GPR_HELPER({addr}," not in txt:
            txt = _replace_once(txt, '#include "sagas_dc.h"\n', '#include "sagas_dc.h"\n#include "tmnt2_ps.h"\n', f"{rel} inc")
            txt = _replace_once(txt, f"void func_{addr}(CPUState* ctx) {{", f"static __attribute__((noinline, cold)) void func_{addr}_lifted(CPUState* ctx) {{", f"{rel} sig")
            txt = txt + f"TMNT2_GPR_HELPER({addr}, {first}, {restore}, func_{addr}_lifted)\n"
            _write(p, txt)
        touched.append(rel)
    return touched


def _refresh_checksums(src: Path, touched: list[str]) -> None:
    sums_p = src / "SOURCE-SHA256SUMS"
    if not sums_p.is_file():
        return
    rows: dict[str, str] = {}
    order: list[str] = []
    for line in _read(sums_p).splitlines():
        if not line.strip():
            continue
        digest, rel = line.split(None, 1)
        rows[rel] = digest
        order.append(rel)
    for rel in touched:
        p = src / rel
        if not p.is_file():
            continue
        rows[rel] = hashlib.sha256(p.read_bytes()).hexdigest()
        if rel not in order:
            order.append(rel)
    order.sort()
    _write(sums_p, "".join(f"{rows[rel]}  {rel}\n" for rel in order))


def apply(source_dir: Path) -> None:
    if not (source_dir / "direct.c").is_file():
        raise SystemExit(f"not a lifted source directory: {source_dir}")

    for h in ("tmnt2_loop.h", "tmnt2_os.h", "tmnt2_ps.h", "tmnt2_rest.h"):
        shutil.copyfile(HERE / h, source_dir / "funcs" / h)

    _patch_nimbus_hand_gx(source_dir)
    _patch_direct_c(source_dir)
    _patch_sagas_dc_h(source_dir)
    _patch_sagas_dc_thunks(source_dir)
    _patch_func_800054F4(source_dir)
    _patch_func_80104240(source_dir)
    _patch_append_wrapper(
        source_dir, "func_801D6F44.c",
        "void func_801D6F44(CPUState* ctx) {",
        "static __attribute__((noinline, cold)) void func_801D6F44_lifted(CPUState* ctx) {",
        "func_801D6F44.inc",
    )
    _patch_func_801D7818(source_dir)
    _patch_replace_wrapper_body(
        source_dir, "func_801DF9F4.c",
        "void func_801DF9F4(CPUState* ctx) {",
        "void func_801DF9F4(CPUState* ctx) {\n"
        "    if (__builtin_expect(ctx->pc == 0x801DF9F4u && sagas_fp_fast, 1)) { tmnt2_801DF9F4(ctx); return; }\n"
        "    func_801DF9F4_orig(ctx);\n"
        "}\n",
    )
    _patch_replace_wrapper_body(
        source_dir, "func_801DFA1C.c",
        "void func_801DFA1C(CPUState* ctx) {",
        "void func_801DFA1C(CPUState* ctx) {\n"
        "    if (__builtin_expect(ctx->pc == 0x801DFA1Cu && sagas_fp_fast, 1)) { tmnt2_801DFA1C(ctx); return; }\n"
        "    func_801DFA1C_orig(ctx);\n"
        "}\n",
    )
    _patch_append_wrapper(
        source_dir, "func_801E1260.c",
        "void func_801E1260(CPUState* ctx) {",
        "static __attribute__((noinline, cold)) void func_801E1260_lifted(CPUState* ctx) {",
        "func_801E1260.inc",
        extra_decl=(
            "int sagas_dct_8020B210(CPUState*, u32);\n",
            "int sagas_dct_8020B210(CPUState*, u32);\nvoid func_801DF9F4(CPUState*);\nvoid func_801DFA1C(CPUState*);\n",
        ),
    )
    _patch_append_wrapper(
        source_dir, "func_801E3644.c",
        "void func_801E3644(CPUState* ctx) {",
        "static __attribute__((noinline, cold)) void func_801E3644_lifted(CPUState* ctx) {",
        "func_801E3644.inc",
        strip_tail_blank=True,
    )
    _patch_append_wrapper(
        source_dir, "func_801E3664.c",
        "void func_801E3664(CPUState* ctx) {",
        "static __attribute__((noinline, cold)) void func_801E3664_lifted(CPUState* ctx) {",
        "func_801E3664.inc",
        strip_tail_blank=True,
    )
    _patch_append_wrapper(
        source_dir, "func_801E7500.c",
        "void func_801E7500(CPUState* ctx) {",
        "static __attribute__((noinline, cold)) void func_801E7500_lifted(CPUState* ctx) {",
        "func_801E7500.inc",
        extra_decl=(
            "int sagas_dct_801DFA1C(CPUState*, u32);\n",
            "int sagas_dct_801DFA1C(CPUState*, u32);\nvoid func_801DF9F4(CPUState*);\nvoid func_801DFA1C(CPUState*);\n",
        ),
    )
    _patch_func_801F2420(source_dir)
    _patch_func_80222BB8(source_dir)
    _patch_blocks_writer(source_dir, "8022E914", "blocks_mean.inc", "tmnt2_blocks_mean")
    _patch_blocks_writer(source_dir, "8022ED0C", "blocks_add.inc", "tmnt2_blocks_add")
    _patch_func_80257B48(source_dir)
    _patch_func_802761C8(source_dir)
    gpr_files = _patch_gpr_helpers(source_dir)

    touched = [
        "direct.c",
        "nimbus_hand_gx.h",
        "funcs/sagas_dc.h",
        "funcs/sagas_dc_thunks.c",
        "funcs/tmnt2_loop.h",
        "funcs/tmnt2_os.h",
        "funcs/tmnt2_ps.h",
        "funcs/tmnt2_rest.h",
        "funcs/func_800054F4.c",
        "funcs/func_80104240.c",
        "funcs/func_801D6F44.c",
        "funcs/func_801D7818.c",
        "funcs/func_801DF9F4.c",
        "funcs/func_801DFA1C.c",
        "funcs/func_801E1260.c",
        "funcs/func_801E3644.c",
        "funcs/func_801E3664.c",
        "funcs/func_801E7500.c",
        "funcs/func_801F2420.c",
        "funcs/func_80222BB8.c",
        "funcs/func_8022E914.c",
        "funcs/func_8022ED0C.c",
        "funcs/func_80257B48.c",
        "funcs/func_802761C8.c",
        *gpr_files,
    ]
    _refresh_checksums(source_dir, touched)


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: apply.py <lifted-source-dir>", file=sys.stderr)
        return 2
    apply(Path(sys.argv[1]).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
