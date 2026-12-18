#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace me::native {

// mirrorsedge-nx (2026-12-03, "approximately half of characters meshes are transparent"): UE3 draws a skinned mesh
// several times with different vertex shaders (depth only, base pass, one pass per light) and tests the later passes
// against the depth the first one wrote. On Xenos every shader gives the same bits for the same position expression.
// On the host the driver fuses a multiply into the add that uses it only when nothing else uses the product, and the
// base pass shares its bone products with the tangent basis while the depth-only shader does not: the two positions
// differ in the last bit, and whole patches of triangles fail the depth test (the world behind shows through, or the
// lighting passes leave them unlit).
// This marks a vertex shader module so every shader evaluates its position the same way: Invariant on the Position
// output and NoContraction on the result of every floating-point arithmetic instruction (what DXC emits for
// `precise`; shaders/XenosRecomp's MASSEFFECT_SHADER_PRECISE_POSITION builds a package that way). The new
// decorations go at the end of the annotations (before the first type). Ids that already carry them are left alone.
// Returns the number of decorations added; 0 leaves the module as it was (also when it cannot be walked).
inline uint32_t ExactVertexMathSpirv(std::vector<uint32_t>& spirv) {
  constexpr uint32_t kOpDecorate = 71, kBuiltIn = 11, kPosition = 0, kInvariant = 18, kNoContraction = 42;
  if (spirv.size() < 5 || spirv[0] != 0x07230203u) return 0;
  std::vector<uint32_t> arithmetic, positions, exact, invariant;
  size_t insert = 0;
  for (size_t i = 5; i < spirv.size();) {
    const uint32_t words = spirv[i] >> 16, op = spirv[i] & 0xFFFFu;
    if (!words || words > spirv.size() - i) return 0;
    if (!insert && op >= 19 && op <= 39) insert = i;  // OpType*: the annotations have ended
    if (op == kOpDecorate && words >= 3) {
      if (spirv[i + 2] == kBuiltIn && words >= 4 && spirv[i + 3] == kPosition) positions.push_back(spirv[i + 1]);
      else if (spirv[i + 2] == kNoContraction) exact.push_back(spirv[i + 1]);
      else if (spirv[i + 2] == kInvariant) invariant.push_back(spirv[i + 1]);
    }
    switch (op) {
      case 127:  // OpFNegate
      case 129:  // OpFAdd
      case 131:  // OpFSub
      case 133:  // OpFMul
      case 136:  // OpFDiv
      case 140:  // OpFRem
      case 141:  // OpFMod
      case 142:  // OpVectorTimesScalar
      case 143:  // OpMatrixTimesScalar
      case 144:  // OpVectorTimesMatrix
      case 145:  // OpMatrixTimesVector
      case 146:  // OpMatrixTimesMatrix
      case 147:  // OpOuterProduct
      case 148:  // OpDot
        // Every op here has the layout [header][Result Type][Result][operands...] (the SPIR-V grammar:
        // OpFNegate 4 words, the binary ones 5), so the result ID is always spirv[i + 2].
        if (words >= 3) arithmetic.push_back(spirv[i + 2]);
        break;
      default:
        break;
    }
    i += words;
  }
  if (!insert) return 0;
  std::sort(exact.begin(), exact.end());
  std::vector<uint32_t> added;
  for (const uint32_t id : positions)
    if (std::find(invariant.begin(), invariant.end(), id) == invariant.end())
      added.insert(added.end(), {(3u << 16) | kOpDecorate, id, kInvariant});
  for (const uint32_t id : arithmetic)
    if (!std::binary_search(exact.begin(), exact.end(), id))
      added.insert(added.end(), {(3u << 16) | kOpDecorate, id, kNoContraction});
  if (added.empty()) return 0;
  spirv.insert(spirv.begin() + std::ptrdiff_t(insert), added.begin(), added.end());
  return uint32_t(added.size() / 3);
}

}  // namespace me::native
