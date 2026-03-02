# MPP Feed Log File Parser

## 1. Key Technologies

- **Zero-copy file access via `boost::interprocess` mmap**: The log file is memory-mapped using
  `boost::interprocess::file_mapping` and `boost::interprocess::mapped_region`. The kernel maps
  file pages directly into the process address space — no `read()` syscall copies data into a user
  buffer. All parsing operates through a raw `const uint8_t*` pointer into the mapped region.
  `advise(advice_sequential)` hints the kernel for sequential read-ahead.
- **C++20 Coroutines + `boost::asio`**: The mmap operation is wrapped in a
  `boost::asio::awaitable<MmapFile>` coroutine and dispatched via `boost::asio::co_spawn` on an
  `io_context`, making I/O naturally composable with async pipelines.
- **BCD time decoding**: The 9-byte Message Time field uses Binary-Coded Decimal encoding.
  Each nibble represents one decimal digit, decoded via bitshift and mask.
- **Extension-bit variable-length encoding**: The Message Length field uses an extension-bit scheme
  where the MSB of each byte signals whether more bytes follow; the lower 7 bits are concatenated
  to form the final value.
- **Endian handling**: Micro Second is 4-byte big-endian (`readUint32BE()`);
  Channel ID is 2-byte little-endian (`readUint16LE()`).

---

## 2. Build & Run

### Using `run.sh` (recommended)

`run.sh` compiles the source and immediately runs the binary, forwarding all arguments:

```bash
# Print to console
./run.sh sample.log

# Save output to a text file
./run.sh sample.log output.txt
```

### Manual build

```bash
g++ -std=c++20 -I/opt/homebrew/include -L/opt/homebrew/lib \
    -o mpp_log_parser mpp_log_parser.cpp
```

### Manual run

```bash
# Print to console
./mpp_log_parser sample.log

# Save output to a text file
./mpp_log_parser sample.log output.txt
```

The second argument is optional. If omitted, output goes to the console. If provided, results are
written to the specified text file.

---

## 3. Unit Tests

### Using `run_test.sh` (recommended)

```bash
./run_test.sh
```

`run_test.sh` compiles the test binary and runs all test cases automatically.

### Manual build & run

```bash
g++ -std=c++20 -I/opt/homebrew/include -L/opt/homebrew/lib \
    -o mpp_log_parser_test mpp_log_parser_test.cpp

./mpp_log_parser_test
```

### Test coverage

| Group | Cases | What is tested |
|-------|-------|----------------|
| `bcdByteToStr` | 3 | Zero, typical values, boundary nibbles |
| `decodeMessageTime` | 4 | Spec example, midnight, end-of-day, ms variation |
| `decodeMessageLength` | 7 | Single-byte (0/max/typical), 2-byte, 3-byte |
| `bytesToHex` | 4 | Single byte, multi-byte, all-zero, empty |
| `readUint32BE` | 5 | Zero, 1, max, known value, high-byte only |
| `readUint16LE` | 5 | Zero, 1, max, byte-order, known value |
| Header integration | 4 | Full parse of 0x86 / 0x84 / 0x82 headers + multi-byte length |
| `MmapFile` (mmap) | 3 | File data pointer, file size, sequential byte access |

---

## 4. Dependencies

| Dependency | Version |
|------------|---------|
| C++ standard | C++20 |
| g++ / clang++ | Apple Clang 14+ or GCC 12+ |
| Boost | 1.74+ (`boost::asio`, `boost::interprocess`) |

---

## 5. File Overview

| File | Description |
|------|-------------|
| `mpp_log_parser.cpp` | Main parser source |
| `mpp_log_parser_test.cpp` | Unit test source |
| `run.sh` | Compile + run script |
| `run_test.sh` | Compile + run all unit tests |
