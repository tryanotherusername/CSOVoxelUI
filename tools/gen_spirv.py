#!/usr/bin/env python3
"""
Generates Vulkan 1.0 / SPIR-V 1.0 bytecode arrays into src/render/ShaderSpirv.h
for cull.comp, voxel.vert, voxel.frag, mdl.vert, and mdl.frag.
"""

import os
import struct

SPIRV_MAGIC = 0x07230203
SPIRV_VERSION_1_0 = 0x00010000

# Opcodes
OpExtInstImport = 11
OpExtInst = 12
OpMemoryModel = 14
OpEntryPoint = 15
OpExecutionMode = 16
OpCapability = 17
OpTypeVoid = 19
OpTypeBool = 20
OpTypeInt = 21
OpTypeFloat = 22
OpTypeVector = 23
OpTypeMatrix = 24
OpTypeImage = 25
OpTypeSampler = 26
OpTypeSampledImage = 27
OpTypeArray = 28
OpTypeRuntimeArray = 29
OpTypeStruct = 30
OpTypePointer = 32
OpTypeFunction = 33
OpConstantTrue = 41
OpConstantFalse = 42
OpConstant = 43
OpConstantComposite = 44
OpVariable = 59
OpLoad = 61
OpStore = 62
OpAccessChain = 65
OpDecorate = 71
OpMemberDecorate = 72
OpVectorShuffle = 79
OpCompositeConstruct = 80
OpCompositeExtract = 81
OpBitcast = 124
OpConvertSToF = 111
OpConvertUToF = 112
OpFAdd = 129
OpFSub = 131
OpFMul = 133
OpVectorTimesScalar = 142
OpMatrixTimesVector = 145
OpDot = 148
OpIAdd = 128
OpSelect = 169
OpFOrdLessThan = 184
OpFOrdGreaterThan = 186
OpUGreaterThanEqual = 175
OpLogicalAnd = 167
OpImageSampleImplicitLod = 87
OpShiftRightLogical = 194
OpBitwiseAnd = 199
OpLoopMerge = 246
OpSelectionMerge = 247
OpLabel = 248
OpBranch = 249
OpBranchConditional = 250
OpReturn = 253
OpKill = 252
OpFunction = 54
OpFunctionEnd = 56

# Constants
CapShader = 1
AddrLogical = 0
MemGLSL450 = 1

ExecVertex = 0
ExecFragment = 4
ExecGLCompute = 5

ExecModeOriginUpperLeft = 7
ExecModeLocalSize = 17

SC_UniformConstant = 0
SC_Input = 1
SC_Uniform = 2
SC_Output = 3
SC_Function = 7
SC_PushConstant = 9

DecBlock = 2
DecBufferBlock = 3
DecColMajor = 5
DecArrayStride = 6
DecMatrixStride = 7
DecBuiltIn = 11
DecFlat = 14
DecNonWritable = 24
DecNonReadable = 25
DecLocation = 30
DecBinding = 33
DecDescriptorSet = 34
DecOffset = 35

BuiltInPosition = 0
BuiltInVertexIndex = 42
BuiltInInstanceIndex = 43
BuiltInGlobalInvocationId = 28

# GLSL.std.450 ext inst IDs
GLSL_FClamp = 43
GLSL_Sin = 13
GLSL_Cos = 14
GLSL_Normalize = 69


def encode_str(s: str) -> list[int]:
    b = s.encode("utf-8") + b"\x00"
    while len(b) % 4 != 0:
        b += b"\x00"
    return list(struct.unpack(f"<{len(b)//4}I", b))


def f32_word(val: float) -> int:
    return struct.unpack("<I", struct.pack("<f", val))[0]


class SpvBuilder:
    def __init__(self):
        self.next_id = 1
        self.caps = []
        self.ext_imports = []
        self.mem_model = []
        self.entry_points = []
        self.exec_modes = []
        self.decorations = []
        self.types_consts = []
        self.functions = []
        self._cache = {}

    def id(self) -> int:
        i = self.next_id
        self.next_id += 1
        return i

    def inst(self, opcode: int, *words: int) -> list[int]:
        wc = 1 + len(words)
        return [(wc << 16) | opcode, *words]

    def add_cap(self, cap: int):
        self.caps.extend(self.inst(OpCapability, cap))

    def add_ext_glsl(self) -> int:
        eid = self.id()
        self.ext_imports.extend(self.inst(OpExtInstImport, eid, *encode_str("GLSL.std.450")))
        return eid

    def set_mem_model(self):
        self.mem_model.extend(self.inst(OpMemoryModel, AddrLogical, MemGLSL450))

    def add_entry_point(self, exec_model: int, fn_id: int, name: str, interfaces: list[int]):
        self.entry_points.extend(
            self.inst(OpEntryPoint, exec_model, fn_id, *encode_str(name), *interfaces)
        )

    def add_exec_mode(self, fn_id: int, mode: int, *params: int):
        self.exec_modes.extend(self.inst(OpExecutionMode, fn_id, mode, *params))

    def decorate(self, target: int, dec: int, *params: int):
        self.decorations.extend(self.inst(OpDecorate, target, dec, *params))

    def member_decorate(self, struct_ty: int, member: int, dec: int, *params: int):
        self.decorations.extend(self.inst(OpMemberDecorate, struct_ty, member, dec, *params))

    def _cached(self, key, op, *args):
        if key in self._cache:
            return self._cache[key]
        tid = self.id()
        self.types_consts.extend(self.inst(op, tid, *args))
        self._cache[key] = tid
        return tid

    def t_void(self): return self._cached(("void",), OpTypeVoid)
    def t_bool(self): return self._cached(("bool",), OpTypeBool)
    def t_int(self, signed=True): return self._cached(("int", signed), OpTypeInt, 32, 1 if signed else 0)
    def t_uint(self): return self.t_int(False)
    def t_float(self): return self._cached(("float",), OpTypeFloat, 32)
    def t_vec(self, elem, n): return self._cached(("vec", elem, n), OpTypeVector, elem, n)
    def t_mat4(self):
        v4 = self.t_vec(self.t_float(), 4)
        return self._cached(("mat4",), OpTypeMatrix, v4, 4)

    def t_array(self, elem, length_const_id):
        return self._cached(("arr", elem, length_const_id), OpTypeArray, elem, length_const_id)

    def t_rt_array(self, elem):
        tid = self.id()
        self.types_consts.extend(self.inst(OpTypeRuntimeArray, tid, elem))
        return tid

    def t_struct(self, *members):
        tid = self.id()
        self.types_consts.extend(self.inst(OpTypeStruct, tid, *members))
        return tid

    def t_ptr(self, sc, base):
        return self._cached(("ptr", sc, base), OpTypePointer, sc, base)

    def t_fn(self, ret, *params):
        return self._cached(("fn", ret, params), OpTypeFunction, ret, *params)

    def t_image2d_array(self):
        return self._cached(("img2darr",), OpTypeImage, self.t_float(), 1, 0, 1, 0, 1, 0)

    def t_sampled_image(self, img_ty):
        return self._cached(("sampimg", img_ty), OpTypeSampledImage, img_ty)

    def c_bool(self, val: bool):
        key = ("cbool", val)
        if key in self._cache: return self._cache[key]
        cid = self.id()
        self.types_consts.extend(self.inst(OpConstantTrue if val else OpConstantFalse, self.t_bool(), cid))
        self._cache[key] = cid
        return cid

    def c_u32(self, val: int):
        val &= 0xFFFFFFFF
        key = ("cu32", val)
        if key in self._cache: return self._cache[key]
        cid = self.id()
        self.types_consts.extend(self.inst(OpConstant, self.t_uint(), cid, val))
        self._cache[key] = cid
        return cid

    def c_i32(self, val: int):
        word = val & 0xFFFFFFFF
        key = ("ci32", word)
        if key in self._cache: return self._cache[key]
        cid = self.id()
        self.types_consts.extend(self.inst(OpConstant, self.t_int(True), cid, word))
        self._cache[key] = cid
        return cid

    def c_f32(self, val: float):
        w = f32_word(val)
        key = ("cf32", w)
        if key in self._cache: return self._cache[key]
        cid = self.id()
        self.types_consts.extend(self.inst(OpConstant, self.t_float(), cid, w))
        self._cache[key] = cid
        return cid

    def c_composite(self, ty, *elems):
        key = ("ccomp", ty, elems)
        if key in self._cache: return self._cache[key]
        cid = self.id()
        self.types_consts.extend(self.inst(OpConstantComposite, ty, cid, *elems))
        self._cache[key] = cid
        return cid

    def g_var(self, ptr_ty, sc) -> int:
        vid = self.id()
        self.types_consts.extend(self.inst(OpVariable, ptr_ty, vid, sc))
        return vid

    def op(self, code: int, res_ty: int, *args: int) -> int:
        rid = self.id()
        self.functions.extend(self.inst(code, res_ty, rid, *args))
        return rid

    def emit(self, code: int, *args: int):
        self.functions.extend(self.inst(code, *args))

    def build(self) -> list[int]:
        header = [SPIRV_MAGIC, SPIRV_VERSION_1_0, 0, self.next_id, 0]
        return (
            header
            + self.caps
            + self.ext_imports
            + self.mem_model
            + self.entry_points
            + self.exec_modes
            + self.decorations
            + self.types_consts
            + self.functions
        )


def build_cull_comp() -> list[int]:
    b = SpvBuilder()
    b.add_cap(CapShader)
    b.set_mem_model()

    t_void = b.t_void()
    t_bool = b.t_bool()
    t_u32 = b.t_uint()
    t_i32 = b.t_int(True)
    t_f32 = b.t_float()
    t_v3u = b.t_vec(t_u32, 3)
    t_v3f = b.t_vec(t_f32, 3)
    t_v4f = b.t_vec(t_f32, 4)

    c_u0 = b.c_u32(0)
    c_u1 = b.c_u32(1)
    c_i0 = b.c_i32(0)
    c_i1 = b.c_i32(1)
    c_i2 = b.c_i32(2)
    c_i3 = b.c_i32(3)
    c_i6 = b.c_i32(6)
    c_f0 = b.c_f32(0.0)
    c_true = b.c_bool(True)
    c_false = b.c_bool(False)

    # Struct ChunkGPUData { vec4 aabbMin; vec4 aabbMax; }
    t_chunk = b.t_struct(t_v4f, t_v4f)
    b.member_decorate(t_chunk, 0, DecOffset, 0)
    b.member_decorate(t_chunk, 1, DecOffset, 16)
    t_chunk_rt = b.t_rt_array(t_chunk)
    b.decorate(t_chunk_rt, DecArrayStride, 32)
    t_chunk_buf = b.t_struct(t_chunk_rt)
    b.member_decorate(t_chunk_buf, 0, DecOffset, 0)
    b.member_decorate(t_chunk_buf, 0, DecNonWritable)
    b.decorate(t_chunk_buf, DecBufferBlock)

    # Struct DrawCommand { uint vertexCount, instanceCount, firstVertex, firstInstance; }
    t_cmd = b.t_struct(t_u32, t_u32, t_u32, t_u32)
    for m in range(4):
        b.member_decorate(t_cmd, m, DecOffset, m * 4)
    t_cmd_rt = b.t_rt_array(t_cmd)
    b.decorate(t_cmd_rt, DecArrayStride, 16)
    t_cmd_buf = b.t_struct(t_cmd_rt)
    b.member_decorate(t_cmd_buf, 0, DecOffset, 0)
    b.member_decorate(t_cmd_buf, 0, DecNonReadable)
    b.decorate(t_cmd_buf, DecBufferBlock)

    # PushConstants { vec4 frustumPlanes[6]; uint totalChunks; }
    t_planes = b.t_array(t_v4f, c_i6)
    b.decorate(t_planes, DecArrayStride, 16)
    t_pc = b.t_struct(t_planes, t_u32)
    b.member_decorate(t_pc, 0, DecOffset, 0)
    b.member_decorate(t_pc, 1, DecOffset, 96)
    b.decorate(t_pc, DecBlock)

    v_chunks = b.g_var(b.t_ptr(SC_Uniform, t_chunk_buf), SC_Uniform)
    b.decorate(v_chunks, DecDescriptorSet, 0)
    b.decorate(v_chunks, DecBinding, 0)

    v_cmds = b.g_var(b.t_ptr(SC_Uniform, t_cmd_buf), SC_Uniform)
    b.decorate(v_cmds, DecDescriptorSet, 0)
    b.decorate(v_cmds, DecBinding, 1)

    v_pc = b.g_var(b.t_ptr(SC_PushConstant, t_pc), SC_PushConstant)

    v_gid = b.g_var(b.t_ptr(SC_Input, t_v3u), SC_Input)
    b.decorate(v_gid, DecBuiltIn, BuiltInGlobalInvocationId)

    fn_main = b.id()
    b.add_entry_point(ExecGLCompute, fn_main, "main", [v_gid])
    b.add_exec_mode(fn_main, ExecModeLocalSize, 64, 1, 1)

    p_u32_in = b.t_ptr(SC_Input, t_u32)
    p_u32_unif = b.t_ptr(SC_Uniform, t_u32)
    p_v4f_unif = b.t_ptr(SC_Uniform, t_v4f)
    p_v4f_pc = b.t_ptr(SC_PushConstant, t_v4f)
    p_u32_pc = b.t_ptr(SC_PushConstant, t_u32)
    p_i32_fn = b.t_ptr(SC_Function, t_i32)
    p_bool_fn = b.t_ptr(SC_Function, t_bool)

    b.emit(OpFunction, t_void, fn_main, 0, b.t_fn(t_void))
    lbl_entry = b.id()
    b.emit(OpLabel, lbl_entry)

    var_i = b.op(OpVariable, p_i32_fn, SC_Function)
    var_vis = b.op(OpVariable, p_bool_fn, SC_Function)

    gid_x_ptr = b.op(OpAccessChain, p_u32_in, v_gid, c_u0)
    idx = b.op(OpLoad, t_u32, gid_x_ptr)
    total_ptr = b.op(OpAccessChain, p_u32_pc, v_pc, c_i1)
    total = b.op(OpLoad, t_u32, total_ptr)
    oob = b.op(OpUGreaterThanEqual, t_bool, idx, total)

    lbl_oob = b.id()
    lbl_work = b.id()
    b.emit(OpSelectionMerge, lbl_work, 0)
    b.emit(OpBranchConditional, oob, lbl_oob, lbl_work)

    b.emit(OpLabel, lbl_oob)
    b.emit(OpReturn)

    b.emit(OpLabel, lbl_work)
    bmin4 = b.op(OpLoad, t_v4f, b.op(OpAccessChain, p_v4f_unif, v_chunks, c_i0, idx, c_i0))
    bmax4 = b.op(OpLoad, t_v4f, b.op(OpAccessChain, p_v4f_unif, v_chunks, c_i0, idx, c_i1))
    bmin = b.op(OpVectorShuffle, t_v3f, bmin4, bmin4, 0, 1, 2)
    bmax = b.op(OpVectorShuffle, t_v3f, bmax4, bmax4, 0, 1, 2)
    fvert = b.op(OpBitcast, t_u32, b.op(OpCompositeExtract, t_f32, bmin4, 3))
    vcount = b.op(OpBitcast, t_u32, b.op(OpCompositeExtract, t_f32, bmax4, 3))

    b.emit(OpStore, var_vis, c_true)
    b.emit(OpStore, var_i, c_i0)

    lbl_loop_hdr = b.id()
    lbl_loop_body = b.id()
    lbl_loop_cont = b.id()
    lbl_loop_end = b.id()

    b.emit(OpBranch, lbl_loop_hdr)
    b.emit(OpLabel, lbl_loop_hdr)
    i_val = b.op(OpLoad, t_i32, var_i)
    vis_val = b.op(OpLoad, t_bool, var_vis)
    cond_i = b.op(177, t_bool, i_val, c_i6)  # OpSLessThan = 177
    loop_cond = b.op(OpLogicalAnd, t_bool, cond_i, vis_val)
    b.emit(OpLoopMerge, lbl_loop_end, lbl_loop_cont, 0)
    b.emit(OpBranchConditional, loop_cond, lbl_loop_body, lbl_loop_end)

    b.emit(OpLabel, lbl_loop_body)
    plane = b.op(OpLoad, t_v4f, b.op(OpAccessChain, p_v4f_pc, v_pc, c_i0, i_val))
    px = b.op(OpCompositeExtract, t_f32, plane, 0)
    py = b.op(OpCompositeExtract, t_f32, plane, 1)
    pz = b.op(OpCompositeExtract, t_f32, plane, 2)
    pw = b.op(OpCompositeExtract, t_f32, plane, 3)

    bmin_x = b.op(OpCompositeExtract, t_f32, bmin, 0)
    bmin_y = b.op(OpCompositeExtract, t_f32, bmin, 1)
    bmin_z = b.op(OpCompositeExtract, t_f32, bmin, 2)
    bmax_x = b.op(OpCompositeExtract, t_f32, bmax, 0)
    bmax_y = b.op(OpCompositeExtract, t_f32, bmax, 1)
    bmax_z = b.op(OpCompositeExtract, t_f32, bmax, 2)

    sx = b.op(OpSelect, t_f32, b.op(OpFOrdGreaterThan, t_bool, px, c_f0), bmax_x, bmin_x)
    sy = b.op(OpSelect, t_f32, b.op(OpFOrdGreaterThan, t_bool, py, c_f0), bmax_y, bmin_y)
    sz = b.op(OpSelect, t_f32, b.op(OpFOrdGreaterThan, t_bool, pz, c_f0), bmax_z, bmin_z)

    p_xyz = b.op(OpVectorShuffle, t_v3f, plane, plane, 0, 1, 2)
    pos_v = b.op(OpCompositeConstruct, t_v3f, sx, sy, sz)
    d = b.op(OpDot, t_f32, p_xyz, pos_v)
    dist = b.op(OpFAdd, t_f32, d, pw)
    outside = b.op(OpFOrdLessThan, t_bool, dist, c_f0)

    lbl_out = b.id()
    lbl_in = b.id()
    b.emit(OpSelectionMerge, lbl_in, 0)
    b.emit(OpBranchConditional, outside, lbl_out, lbl_in)
    b.emit(OpLabel, lbl_out)
    b.emit(OpStore, var_vis, c_false)
    b.emit(OpBranch, lbl_in)
    b.emit(OpLabel, lbl_in)
    b.emit(OpBranch, lbl_loop_cont)

    b.emit(OpLabel, lbl_loop_cont)
    i_next = b.op(OpIAdd, t_i32, i_val, c_i1)
    b.emit(OpStore, var_i, i_next)
    b.emit(OpBranch, lbl_loop_hdr)

    b.emit(OpLabel, lbl_loop_end)
    final_vis = b.op(OpLoad, t_bool, var_vis)
    out_vcount = b.op(OpSelect, t_u32, final_vis, vcount, c_u0)

    b.emit(OpStore, b.op(OpAccessChain, p_u32_unif, v_cmds, c_i0, idx, c_i0), out_vcount)
    b.emit(OpStore, b.op(OpAccessChain, p_u32_unif, v_cmds, c_i0, idx, c_i1), c_u1)
    b.emit(OpStore, b.op(OpAccessChain, p_u32_unif, v_cmds, c_i0, idx, c_i2), fvert)
    b.emit(OpStore, b.op(OpAccessChain, p_u32_unif, v_cmds, c_i0, idx, c_i3), idx)
    b.emit(OpReturn)
    b.emit(OpFunctionEnd)
    return b.build()


def build_voxel_vert() -> list[int]:
    b = SpvBuilder()
    b.add_cap(CapShader)
    b.set_mem_model()

    t_void = b.t_void()
    t_u32 = b.t_uint()
    t_i32 = b.t_int(True)
    t_f32 = b.t_float()
    t_v2f = b.t_vec(t_f32, 2)
    t_v3f = b.t_vec(t_f32, 3)
    t_v4f = b.t_vec(t_f32, 4)
    t_m4f = b.t_mat4()

    c_i0 = b.c_i32(0)
    c_i4 = b.c_i32(4)
    c_i6 = b.c_i32(6)
    c_u6 = b.c_u32(6)
    c_u12 = b.c_u32(12)
    c_u16 = b.c_u32(16)
    c_u18 = b.c_u32(18)
    c_u21 = b.c_u32(21)
    c_u24 = b.c_u32(24)
    c_mask6 = b.c_u32(0x3F)
    c_mask3 = b.c_u32(0x7)
    c_mask2 = b.c_u32(0x3)
    c_mask16 = b.c_u32(0xFFFF)
    c_mask8 = b.c_u32(0xFF)
    c_f1 = b.c_f32(1.0)
    c_f40 = b.c_f32(40.0)

    t_arr6 = b.t_array(t_f32, c_i6)
    b.decorate(t_arr6, DecArrayStride, 4)
    t_arr4 = b.t_array(t_f32, c_i4)
    b.decorate(t_arr4, DecArrayStride, 4)
    c_face_shade = b.c_composite(t_arr6, b.c_f32(0.80), b.c_f32(0.75), b.c_f32(0.85), b.c_f32(0.70), b.c_f32(1.00), b.c_f32(0.50))
    c_ao_curve = b.c_composite(t_arr4, b.c_f32(0.45), b.c_f32(0.65), b.c_f32(0.85), b.c_f32(1.00))

    # ChunkBuffer
    t_chunk = b.t_struct(t_v4f, t_v4f)
    b.member_decorate(t_chunk, 0, DecOffset, 0)
    b.member_decorate(t_chunk, 1, DecOffset, 16)
    t_chunk_rt = b.t_rt_array(t_chunk)
    b.decorate(t_chunk_rt, DecArrayStride, 32)
    t_chunk_buf = b.t_struct(t_chunk_rt)
    b.member_decorate(t_chunk_buf, 0, DecOffset, 0)
    b.member_decorate(t_chunk_buf, 0, DecNonWritable)
    b.decorate(t_chunk_buf, DecBufferBlock)

    # CameraPC { mat4 viewProj; }
    t_pc = b.t_struct(t_m4f)
    b.member_decorate(t_pc, 0, DecColMajor)
    b.member_decorate(t_pc, 0, DecMatrixStride, 16)
    b.member_decorate(t_pc, 0, DecOffset, 0)
    b.decorate(t_pc, DecBlock)

    v_chunks = b.g_var(b.t_ptr(SC_Uniform, t_chunk_buf), SC_Uniform)
    b.decorate(v_chunks, DecDescriptorSet, 0)
    b.decorate(v_chunks, DecBinding, 0)
    v_pc = b.g_var(b.t_ptr(SC_PushConstant, t_pc), SC_PushConstant)

    v_in0 = b.g_var(b.t_ptr(SC_Input, t_u32), SC_Input)
    b.decorate(v_in0, DecLocation, 0)
    v_in1 = b.g_var(b.t_ptr(SC_Input, t_u32), SC_Input)
    b.decorate(v_in1, DecLocation, 1)
    v_inst = b.g_var(b.t_ptr(SC_Input, t_i32), SC_Input)
    b.decorate(v_inst, DecBuiltIn, BuiltInInstanceIndex)

    v_out_uv = b.g_var(b.t_ptr(SC_Output, t_v2f), SC_Output)
    b.decorate(v_out_uv, DecLocation, 0)
    v_out_tex = b.g_var(b.t_ptr(SC_Output, t_u32), SC_Output)
    b.decorate(v_out_tex, DecLocation, 1)
    b.decorate(v_out_tex, DecFlat)
    v_out_light = b.g_var(b.t_ptr(SC_Output, t_f32), SC_Output)
    b.decorate(v_out_light, DecLocation, 2)
    v_pos = b.g_var(b.t_ptr(SC_Output, t_v4f), SC_Output)
    b.decorate(v_pos, DecBuiltIn, BuiltInPosition)

    fn_main = b.id()
    b.add_entry_point(ExecVertex, fn_main, "main", [v_in0, v_in1, v_inst, v_out_uv, v_out_tex, v_out_light, v_pos])

    b.emit(OpFunction, t_void, fn_main, 0, b.t_fn(t_void))
    b.emit(OpLabel, b.id())

    var_shade = b.op(OpVariable, b.t_ptr(SC_Function, t_arr6), SC_Function)
    var_ao = b.op(OpVariable, b.t_ptr(SC_Function, t_arr4), SC_Function)
    b.emit(OpStore, var_shade, c_face_shade)
    b.emit(OpStore, var_ao, c_ao_curve)

    d0 = b.op(OpLoad, t_u32, v_in0)
    d1 = b.op(OpLoad, t_u32, v_in1)

    ux = b.op(OpBitwiseAnd, t_u32, d0, c_mask6)
    uy = b.op(OpBitwiseAnd, t_u32, b.op(OpShiftRightLogical, t_u32, d0, c_u6), c_mask6)
    uz = b.op(OpBitwiseAnd, t_u32, b.op(OpShiftRightLogical, t_u32, d0, c_u12), c_mask6)
    nidx = b.op(OpBitwiseAnd, t_u32, b.op(OpShiftRightLogical, t_u32, d0, c_u18), c_mask3)
    ao = b.op(OpBitwiseAnd, t_u32, b.op(OpShiftRightLogical, t_u32, d0, c_u21), c_mask2)

    fx = b.op(OpConvertUToF, t_f32, ux)
    fy = b.op(OpConvertUToF, t_f32, uy)
    fz = b.op(OpConvertUToF, t_f32, uz)
    local_pos = b.op(OpCompositeConstruct, t_v3f, fx, fy, fz)

    tex_id = b.op(OpBitwiseAnd, t_u32, d1, c_mask16)
    uu = b.op(OpBitwiseAnd, t_u32, b.op(OpShiftRightLogical, t_u32, d1, c_u16), c_mask8)
    vv = b.op(OpBitwiseAnd, t_u32, b.op(OpShiftRightLogical, t_u32, d1, c_u24), c_mask8)
    fu = b.op(OpConvertUToF, t_f32, uu)
    fv = b.op(OpConvertUToF, t_f32, vv)
    uv = b.op(OpCompositeConstruct, t_v2f, fu, fv)

    p_f32_fn = b.t_ptr(SC_Function, t_f32)
    shade_val = b.op(OpLoad, t_f32, b.op(OpAccessChain, p_f32_fn, var_shade, nidx))
    ao_val = b.op(OpLoad, t_f32, b.op(OpAccessChain, p_f32_fn, var_ao, ao))
    light = b.op(OpFMul, t_f32, shade_val, ao_val)

    b.emit(OpStore, v_out_uv, uv)
    b.emit(OpStore, v_out_tex, tex_id)
    b.emit(OpStore, v_out_light, light)

    inst_idx = b.op(OpLoad, t_i32, v_inst)
    aabb_min4 = b.op(OpLoad, t_v4f, b.op(OpAccessChain, b.t_ptr(SC_Uniform, t_v4f), v_chunks, c_i0, inst_idx, c_i0))
    aabb_min3 = b.op(OpVectorShuffle, t_v3f, aabb_min4, aabb_min4, 0, 1, 2)
    scaled_pos = b.op(OpVectorTimesScalar, t_v3f, local_pos, c_f40)
    world_pos = b.op(OpFAdd, t_v3f, aabb_min3, scaled_pos)
    wp4 = b.op(OpCompositeConstruct, t_v4f,
               b.op(OpCompositeExtract, t_f32, world_pos, 0),
               b.op(OpCompositeExtract, t_f32, world_pos, 1),
               b.op(OpCompositeExtract, t_f32, world_pos, 2),
               c_f1)

    mvp = b.op(OpLoad, t_m4f, b.op(OpAccessChain, b.t_ptr(SC_PushConstant, t_m4f), v_pc, c_i0))
    clip = b.op(OpMatrixTimesVector, t_v4f, mvp, wp4)
    b.emit(OpStore, v_pos, clip)
    b.emit(OpReturn)
    b.emit(OpFunctionEnd)
    return b.build()


def build_voxel_frag() -> list[int]:
    b = SpvBuilder()
    b.add_cap(CapShader)
    b.set_mem_model()

    t_void = b.t_void()
    t_bool = b.t_bool()
    t_u32 = b.t_uint()
    t_f32 = b.t_float()
    t_v2f = b.t_vec(t_f32, 2)
    t_v3f = b.t_vec(t_f32, 3)
    t_v4f = b.t_vec(t_f32, 4)
    t_img = b.t_image2d_array()
    t_samp = b.t_sampled_image(t_img)

    c_half = b.c_f32(0.5)
    c_one = b.c_f32(1.0)

    v_sampler = b.g_var(b.t_ptr(SC_UniformConstant, t_samp), SC_UniformConstant)
    b.decorate(v_sampler, DecDescriptorSet, 1)
    b.decorate(v_sampler, DecBinding, 0)

    v_in_uv = b.g_var(b.t_ptr(SC_Input, t_v2f), SC_Input)
    b.decorate(v_in_uv, DecLocation, 0)
    v_in_tex = b.g_var(b.t_ptr(SC_Input, t_u32), SC_Input)
    b.decorate(v_in_tex, DecLocation, 1)
    b.decorate(v_in_tex, DecFlat)
    v_in_light = b.g_var(b.t_ptr(SC_Input, t_f32), SC_Input)
    b.decorate(v_in_light, DecLocation, 2)
    v_out_col = b.g_var(b.t_ptr(SC_Output, t_v4f), SC_Output)
    b.decorate(v_out_col, DecLocation, 0)

    fn_main = b.id()
    b.add_entry_point(ExecFragment, fn_main, "main", [v_in_uv, v_in_tex, v_in_light, v_out_col])
    b.add_exec_mode(fn_main, ExecModeOriginUpperLeft)

    b.emit(OpFunction, t_void, fn_main, 0, b.t_fn(t_void))
    b.emit(OpLabel, b.id())

    uv = b.op(OpLoad, t_v2f, v_in_uv)
    tex_id = b.op(OpLoad, t_u32, v_in_tex)
    layer = b.op(OpConvertUToF, t_f32, tex_id)
    coord = b.op(OpCompositeConstruct, t_v3f,
                 b.op(OpCompositeExtract, t_f32, uv, 0),
                 b.op(OpCompositeExtract, t_f32, uv, 1),
                 layer)
    samp = b.op(OpLoad, t_samp, v_sampler)
    texel = b.op(OpImageSampleImplicitLod, t_v4f, samp, coord)
    alpha = b.op(OpCompositeExtract, t_f32, texel, 3)
    disc = b.op(OpFOrdLessThan, t_bool, alpha, c_half)

    lbl_kill = b.id()
    lbl_keep = b.id()
    b.emit(OpSelectionMerge, lbl_keep, 0)
    b.emit(OpBranchConditional, disc, lbl_kill, lbl_keep)

    b.emit(OpLabel, lbl_kill)
    b.emit(OpKill)

    b.emit(OpLabel, lbl_keep)
    light = b.op(OpLoad, t_f32, v_in_light)
    rgb = b.op(OpVectorShuffle, t_v3f, texel, texel, 0, 1, 2)
    lit = b.op(OpVectorTimesScalar, t_v3f, rgb, light)
    out4 = b.op(OpCompositeConstruct, t_v4f,
                b.op(OpCompositeExtract, t_f32, lit, 0),
                b.op(OpCompositeExtract, t_f32, lit, 1),
                b.op(OpCompositeExtract, t_f32, lit, 2),
                c_one)
    b.emit(OpStore, v_out_col, out4)
    b.emit(OpReturn)
    b.emit(OpFunctionEnd)
    return b.build()


def build_mdl_vert() -> list[int]:
    b = SpvBuilder()
    b.add_cap(CapShader)
    glsl = b.add_ext_glsl()
    b.set_mem_model()

    t_void = b.t_void()
    t_bool = b.t_bool()
    t_u32 = b.t_uint()
    t_i32 = b.t_int(True)
    t_f32 = b.t_float()
    t_v2f = b.t_vec(t_f32, 2)
    t_v3f = b.t_vec(t_f32, 3)
    t_v4f = b.t_vec(t_f32, 4)
    t_m4f = b.t_mat4()

    c_i0 = b.c_i32(0)
    c_i1 = b.c_i32(1)
    c_f1 = b.c_f32(1.0)
    c_055 = b.c_f32(0.55)
    c_045 = b.c_f32(0.45)
    c_025 = b.c_f32(0.25)
    c_05 = b.c_f32(0.5)
    c_sun = b.c_composite(t_v3f, b.c_f32(0.4), b.c_f32(0.5), b.c_f32(0.8))

    t_inst = b.t_struct(t_v4f, t_v4f)
    b.member_decorate(t_inst, 0, DecOffset, 0)
    b.member_decorate(t_inst, 1, DecOffset, 16)
    t_inst_rt = b.t_rt_array(t_inst)
    b.decorate(t_inst_rt, DecArrayStride, 32)
    t_inst_buf = b.t_struct(t_inst_rt)
    b.member_decorate(t_inst_buf, 0, DecOffset, 0)
    b.member_decorate(t_inst_buf, 0, DecNonWritable)
    b.decorate(t_inst_buf, DecBufferBlock)

    t_pc = b.t_struct(t_m4f)
    b.member_decorate(t_pc, 0, DecColMajor)
    b.member_decorate(t_pc, 0, DecMatrixStride, 16)
    b.member_decorate(t_pc, 0, DecOffset, 0)
    b.decorate(t_pc, DecBlock)

    v_insts = b.g_var(b.t_ptr(SC_Uniform, t_inst_buf), SC_Uniform)
    b.decorate(v_insts, DecDescriptorSet, 0)
    b.decorate(v_insts, DecBinding, 0)
    v_pc = b.g_var(b.t_ptr(SC_PushConstant, t_pc), SC_PushConstant)

    v_in_pos = b.g_var(b.t_ptr(SC_Input, t_v3f), SC_Input)
    b.decorate(v_in_pos, DecLocation, 0)
    v_in_norm = b.g_var(b.t_ptr(SC_Input, t_v3f), SC_Input)
    b.decorate(v_in_norm, DecLocation, 1)
    v_in_uv = b.g_var(b.t_ptr(SC_Input, t_v2f), SC_Input)
    b.decorate(v_in_uv, DecLocation, 2)
    v_in_tex = b.g_var(b.t_ptr(SC_Input, t_u32), SC_Input)
    b.decorate(v_in_tex, DecLocation, 3)
    v_inst_idx = b.g_var(b.t_ptr(SC_Input, t_i32), SC_Input)
    b.decorate(v_inst_idx, DecBuiltIn, BuiltInInstanceIndex)

    v_out_uv = b.g_var(b.t_ptr(SC_Output, t_v2f), SC_Output)
    b.decorate(v_out_uv, DecLocation, 0)
    v_out_tex = b.g_var(b.t_ptr(SC_Output, t_u32), SC_Output)
    b.decorate(v_out_tex, DecLocation, 1)
    b.decorate(v_out_tex, DecFlat)
    v_out_light = b.g_var(b.t_ptr(SC_Output, t_f32), SC_Output)
    b.decorate(v_out_light, DecLocation, 2)
    v_out_alpha = b.g_var(b.t_ptr(SC_Output, t_f32), SC_Output)
    b.decorate(v_out_alpha, DecLocation, 3)
    t_per_vert = b.t_struct(t_v4f)
    b.member_decorate(t_per_vert, 0, DecBuiltIn, BuiltInPosition)
    b.decorate(t_per_vert, DecBlock)
    v_pos = b.g_var(b.t_ptr(SC_Output, t_per_vert), SC_Output)

    fn_main = b.id()
    b.add_entry_point(ExecVertex, fn_main, "main", [
        v_in_pos, v_in_norm, v_in_uv, v_in_tex, v_inst_idx,
        v_out_uv, v_out_tex, v_out_light, v_out_alpha, v_pos
    ])

    b.emit(OpFunction, t_void, fn_main, 0, b.t_fn(t_void))
    b.emit(OpLabel, b.id())

    iid = b.op(OpLoad, t_i32, v_inst_idx)
    p_v4f_u = b.t_ptr(SC_Uniform, t_v4f)
    pos_yaw = b.op(OpLoad, t_v4f, b.op(OpAccessChain, p_v4f_u, v_insts, c_i0, iid, c_i0))
    sc_al_m = b.op(OpLoad, t_v4f, b.op(OpAccessChain, p_v4f_u, v_insts, c_i0, iid, c_i1))

    yaw = b.op(OpCompositeExtract, t_f32, pos_yaw, 3)
    scale = b.op(OpCompositeExtract, t_f32, sc_al_m, 0)
    alpha = b.op(OpCompositeExtract, t_f32, sc_al_m, 1)
    fullbright = b.op(OpCompositeExtract, t_f32, sc_al_m, 3)

    c = b.op(OpExtInst, t_f32, glsl, GLSL_Cos, yaw)
    s = b.op(OpExtInst, t_f32, glsl, GLSL_Sin, yaw)

    in_p = b.op(OpVectorTimesScalar, t_v3f, b.op(OpLoad, t_v3f, v_in_pos), scale)
    px = b.op(OpCompositeExtract, t_f32, in_p, 0)
    py = b.op(OpCompositeExtract, t_f32, in_p, 1)
    pz = b.op(OpCompositeExtract, t_f32, in_p, 2)

    rx = b.op(OpFSub, t_f32, b.op(OpFMul, t_f32, px, c), b.op(OpFMul, t_f32, py, s))
    ry = b.op(OpFAdd, t_f32, b.op(OpFMul, t_f32, px, s), b.op(OpFMul, t_f32, py, c))
    wx = b.op(OpFAdd, t_f32, rx, b.op(OpCompositeExtract, t_f32, pos_yaw, 0))
    wy = b.op(OpFAdd, t_f32, ry, b.op(OpCompositeExtract, t_f32, pos_yaw, 1))
    wz = b.op(OpFAdd, t_f32, pz, b.op(OpCompositeExtract, t_f32, pos_yaw, 2))
    wp4 = b.op(OpCompositeConstruct, t_v4f, wx, wy, wz, c_f1)

    in_n = b.op(OpLoad, t_v3f, v_in_norm)
    nx = b.op(OpCompositeExtract, t_f32, in_n, 0)
    ny = b.op(OpCompositeExtract, t_f32, in_n, 1)
    nz = b.op(OpCompositeExtract, t_f32, in_n, 2)
    rnx = b.op(OpFSub, t_f32, b.op(OpFMul, t_f32, nx, c), b.op(OpFMul, t_f32, ny, s))
    rny = b.op(OpFAdd, t_f32, b.op(OpFMul, t_f32, nx, s), b.op(OpFMul, t_f32, ny, c))
    rn = b.op(OpExtInst, t_v3f, glsl, GLSL_Normalize, b.op(OpCompositeConstruct, t_v3f, rnx, rny, nz))
    sun = b.op(OpExtInst, t_v3f, glsl, GLSL_Normalize, c_sun)
    ndotl = b.op(OpDot, t_f32, rn, sun)
    raw_light = b.op(OpFAdd, t_f32, b.op(OpFMul, t_f32, ndotl, c_055), c_045)
    light = b.op(OpExtInst, t_f32, glsl, GLSL_FClamp, raw_light, c_025, c_f1)
    is_fb = b.op(OpFOrdGreaterThan, t_bool, fullbright, c_05)
    final_light = b.op(OpSelect, t_f32, is_fb, c_f1, light)

    b.emit(OpStore, v_out_uv, b.op(OpLoad, t_v2f, v_in_uv))
    b.emit(OpStore, v_out_tex, b.op(OpLoad, t_u32, v_in_tex))
    b.emit(OpStore, v_out_light, final_light)
    b.emit(OpStore, v_out_alpha, alpha)

    mvp = b.op(OpLoad, t_m4f, b.op(OpAccessChain, b.t_ptr(SC_PushConstant, t_m4f), v_pc, c_i0))
    clip = b.op(OpMatrixTimesVector, t_v4f, mvp, wp4)
    pos_ptr = b.op(OpAccessChain, b.t_ptr(SC_Output, t_v4f), v_pos, c_i0)
    b.emit(OpStore, pos_ptr, clip)
    b.emit(OpReturn)
    b.emit(OpFunctionEnd)
    return b.build()


def build_mdl_frag() -> list[int]:
    b = SpvBuilder()
    b.add_cap(CapShader)
    b.set_mem_model()

    t_void = b.t_void()
    t_bool = b.t_bool()
    t_u32 = b.t_uint()
    t_f32 = b.t_float()
    t_v2f = b.t_vec(t_f32, 2)
    t_v3f = b.t_vec(t_f32, 3)
    t_v4f = b.t_vec(t_f32, 4)
    t_img = b.t_image2d_array()
    t_samp = b.t_sampled_image(t_img)

    c_half = b.c_f32(0.5)

    v_sampler = b.g_var(b.t_ptr(SC_UniformConstant, t_samp), SC_UniformConstant)
    b.decorate(v_sampler, DecDescriptorSet, 1)
    b.decorate(v_sampler, DecBinding, 0)

    v_in_uv = b.g_var(b.t_ptr(SC_Input, t_v2f), SC_Input)
    b.decorate(v_in_uv, DecLocation, 0)
    v_in_tex = b.g_var(b.t_ptr(SC_Input, t_u32), SC_Input)
    b.decorate(v_in_tex, DecLocation, 1)
    b.decorate(v_in_tex, DecFlat)
    v_in_light = b.g_var(b.t_ptr(SC_Input, t_f32), SC_Input)
    b.decorate(v_in_light, DecLocation, 2)
    v_in_alpha = b.g_var(b.t_ptr(SC_Input, t_f32), SC_Input)
    b.decorate(v_in_alpha, DecLocation, 3)
    v_out_col = b.g_var(b.t_ptr(SC_Output, t_v4f), SC_Output)
    b.decorate(v_out_col, DecLocation, 0)

    fn_main = b.id()
    b.add_entry_point(ExecFragment, fn_main, "main", [v_in_uv, v_in_tex, v_in_light, v_in_alpha, v_out_col])
    b.add_exec_mode(fn_main, ExecModeOriginUpperLeft)

    b.emit(OpFunction, t_void, fn_main, 0, b.t_fn(t_void))
    b.emit(OpLabel, b.id())

    uv = b.op(OpLoad, t_v2f, v_in_uv)
    tex_id = b.op(OpLoad, t_u32, v_in_tex)
    layer = b.op(OpConvertUToF, t_f32, tex_id)
    coord = b.op(OpCompositeConstruct, t_v3f,
                 b.op(OpCompositeExtract, t_f32, uv, 0),
                 b.op(OpCompositeExtract, t_f32, uv, 1),
                 layer)
    samp = b.op(OpLoad, t_samp, v_sampler)
    texel = b.op(OpImageSampleImplicitLod, t_v4f, samp, coord)
    tex_a = b.op(OpCompositeExtract, t_f32, texel, 3)
    in_a = b.op(OpLoad, t_f32, v_in_alpha)
    a = b.op(OpFMul, t_f32, tex_a, in_a)
    disc = b.op(OpFOrdLessThan, t_bool, a, c_half)

    lbl_kill = b.id()
    lbl_keep = b.id()
    b.emit(OpSelectionMerge, lbl_keep, 0)
    b.emit(OpBranchConditional, disc, lbl_kill, lbl_keep)

    b.emit(OpLabel, lbl_kill)
    b.emit(OpKill)

    b.emit(OpLabel, lbl_keep)
    light = b.op(OpLoad, t_f32, v_in_light)
    rgb = b.op(OpVectorShuffle, t_v3f, texel, texel, 0, 1, 2)
    lit = b.op(OpVectorTimesScalar, t_v3f, rgb, light)
    out4 = b.op(OpCompositeConstruct, t_v4f,
                b.op(OpCompositeExtract, t_f32, lit, 0),
                b.op(OpCompositeExtract, t_f32, lit, 1),
                b.op(OpCompositeExtract, t_f32, lit, 2),
                a)
    b.emit(OpStore, v_out_col, out4)
    b.emit(OpReturn)
    b.emit(OpFunctionEnd)
    return b.build()


def format_array(name: str, words: list[int]) -> str:
    lines = [f"inline constexpr uint32_t {name}[] = {{"]
    for i in range(0, len(words), 8):
        chunk = ", ".join(f"0x{w:08x}u" for w in words[i:i+8])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = os.path.join(root, "src", "render", "ShaderSpirv.h")
    shaders = [
        ("kCullCompSpirv", build_cull_comp()),
        ("kVoxelVertSpirv", build_voxel_vert()),
        ("kVoxelFragSpirv", build_voxel_frag()),
        ("kMdlVertSpirv", build_mdl_vert()),
        ("kMdlFragSpirv", build_mdl_frag()),
    ]
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("#pragma once\n#include <cstdint>\n\n")
        for name, words in shaders:
            f.write(format_array(name, words))
            f.write("\n\n")
    print(f"Generated {out_path} ({sum(len(w) for _, w in shaders)} SPIR-V words total)")


if __name__ == "__main__":
    main()
