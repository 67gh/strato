# Vendored ASTC decoder (ARM astc-encoder, decode-only subset)

This directory contains an unmodified subset of the ARM **astc-encoder** reference
codec, taken from the roll that Google SwiftShader maintains at
https://github.com/google/swiftshader/tree/master/third_party/astc-encoder
(retrieved 2026-12-20 from the `master` branch).

## Why it is here

Strato needs a CPU fallback for decoding guest ASTC textures on host GPUs that do
not advertise hardware ASTC support (see `gpu/texture/astc_decoder.h` for the
wrapper used by the texture manager). SwiftShader uses this exact subset for its
own software ASTC decoding (`src/Device/ASTC_Decoder.cpp`), which is the same
precedent the existing `bc_decoder.cpp` follows for BCn.

Only the **decode** path of the codec is vendored (physical block parsing,
partition/weight/endpoint tables, symbolic decompression, ISE decoding). The
encoder, search/optimisation and command-line frontend are not included, as the
emulator never encodes ASTC on the CPU.

## Files

| File | Role |
|---|---|
| `astc_codec_internals.h` | Core declarations shared by all codec files |
| `astc_mathlib.h` / `astc_mathlib.cpp` / `astc_mathlib_softfloat.cpp` | Math types and portable fallbacks |
| `astc_block_sizes2.cpp` | Block size descriptors (partition/decimation table construction) |
| `astc_partition_tables.cpp` | Partition tables per block size |
| `astc_weight_quant_xfer_tables.cpp` | Weight quantization transfer tables |
| `astc_quantization.cpp` | Quantization mode tables and ISE helpers |
| `astc_integer_sequence.cpp` | Integer sequence encoding/decoding |
| `astc_color_unquantize.cpp` | Endpoint color unquantization tables |
| `astc_symbolic_physical.cpp` | `physical_to_symbolic` block parsing |
| `astc_decompress_symbolic.cpp` | `decompress_symbolic_block` texel reconstruction |
| `astc_image_load_store.cpp` | ISE bit unpacking used by the decoder |
| `LICENSE.txt` | Apache License 2.0 (Copyright 2011-2020 Arm Limited) |

## License

Apache License 2.0, Copyright 2011-2020 Arm Limited (see `LICENSE.txt`).
The files are kept byte-identical to upstream so future refreshes are trivial;
do not reformat them. All Strato-specific code lives outside this directory
(`gpu/texture/astc_decoder.{h,cpp}`, MPL-2.0).
