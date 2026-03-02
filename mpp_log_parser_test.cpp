// Unit tests for mpp_log_parser utility functions
// Build: g++ -std=c++20 -I/opt/homebrew/include -L/opt/homebrew/lib -o mpp_log_parser_test mpp_log_parser_test.cpp
// Run:   ./mpp_log_parser_test

#include <iostream>
#include <cassert>
#include <cstring>
#include <string>
#include <cstdint>
#include <sstream>
#include <fstream>
#include <stdexcept>

// Pull in all utility functions from the main source without conflicting main()
#define main original_main
#include "mpp_log_parser.cpp"
#undef main

// -----------------------------------------------------------------------
// Minimal test framework
// -----------------------------------------------------------------------

static int g_passed = 0;
static int g_failed = 0;

#define TEST(name) \
    do { \
        std::cout << "  [RUN ] " #name << std::endl; \
        try { \
            test_##name(); \
            ++g_passed; \
            std::cout << "  [PASS] " #name << std::endl; \
        } catch (const std::exception& e) { \
            ++g_failed; \
            std::cout << "  [FAIL] " #name ": " << e.what() << std::endl; \
        } catch (...) { \
            ++g_failed; \
            std::cout << "  [FAIL] " #name " (unknown exception)" << std::endl; \
        } \
    } while (0)

#define ASSERT_EQ(actual, expected) \
    do { \
        auto _a = (actual); \
        auto _e = (expected); \
        if (_a != _e) { \
            std::ostringstream _os; \
            _os << "ASSERT_EQ failed\n" \
                << "    expr:     " #actual "\n" \
                << "    actual:   " << _a << "\n" \
                << "    expected: " << _e << "\n" \
                << "    at " __FILE__ ":" << __LINE__; \
            throw std::runtime_error(_os.str()); \
        } \
    } while (0)

// -----------------------------------------------------------------------
// bcdByteToStr
// -----------------------------------------------------------------------

void test_bcdByteToStr_zero()            { ASSERT_EQ(bcdByteToStr(0x00), "00"); }
void test_bcdByteToStr_typical()         { ASSERT_EQ(bcdByteToStr(0x12), "12");
                                           ASSERT_EQ(bcdByteToStr(0x99), "99");
                                           ASSERT_EQ(bcdByteToStr(0x50), "50"); }
void test_bcdByteToStr_boundary_nibbles(){ ASSERT_EQ(bcdByteToStr(0x09), "09");
                                           ASSERT_EQ(bcdByteToStr(0x90), "90");
                                           ASSERT_EQ(bcdByteToStr(0x10), "10"); }

// -----------------------------------------------------------------------
// decodeMessageTime
// -----------------------------------------------------------------------

void test_decodeMessageTime_spec_example() {
    // 20 13 10 17 23 05 17 90 10 -> 2013-10-17 23:05:17.901
    uint8_t t[9] = {0x20,0x13,0x10,0x17,0x23,0x05,0x17,0x90,0x10};
    ASSERT_EQ(decodeMessageTime(t), "2013-10-17 23:05:17.901");
}

void test_decodeMessageTime_midnight() {
    uint8_t t[9] = {0x20,0x25,0x01,0x01,0x00,0x00,0x00,0x00,0x00};
    ASSERT_EQ(decodeMessageTime(t), "2025-01-01 00:00:00.000");
}

void test_decodeMessageTime_end_of_day() {
    uint8_t t[9] = {0x20,0x24,0x12,0x31,0x23,0x59,0x59,0x99,0x90};
    ASSERT_EQ(decodeMessageTime(t), "2024-12-31 23:59:59.999");
}

void test_decodeMessageTime_ms_variation() {
    // 2026-03-02 14:30:45.123
    uint8_t t[9] = {0x20,0x26,0x03,0x02,0x14,0x30,0x45,0x12,0x30};
    ASSERT_EQ(decodeMessageTime(t), "2026-03-02 14:30:45.123");
}

// -----------------------------------------------------------------------
// decodeMessageLength
// -----------------------------------------------------------------------

void test_decodeMessageLength_single_zero() {
    uint8_t d[] = {0x00};
    uint32_t c = 0;
    ASSERT_EQ(decodeMessageLength(d, c), 0u);
    ASSERT_EQ(c, 1u);
}

void test_decodeMessageLength_single_typical() {
    uint8_t d[] = {0x32}; // 50
    uint32_t c = 0;
    ASSERT_EQ(decodeMessageLength(d, c), 50u);
    ASSERT_EQ(c, 1u);
}

void test_decodeMessageLength_single_max() {
    uint8_t d[] = {0x7F}; // 127
    uint32_t c = 0;
    ASSERT_EQ(decodeMessageLength(d, c), 127u);
    ASSERT_EQ(c, 1u);
}

void test_decodeMessageLength_two_bytes_128() {
    // 128 -> 0x81 0x00
    uint8_t d[] = {0x81, 0x00};
    uint32_t c = 0;
    ASSERT_EQ(decodeMessageLength(d, c), 128u);
    ASSERT_EQ(c, 2u);
}

void test_decodeMessageLength_two_bytes_257() {
    // 257 -> ext=1,val=2 | ext=0,val=1 -> (2<<7)|1 = 257
    uint8_t d[] = {0x82, 0x01};
    uint32_t c = 0;
    ASSERT_EQ(decodeMessageLength(d, c), 257u);
    ASSERT_EQ(c, 2u);
}

void test_decodeMessageLength_two_bytes_200() {
    // 200: 0x81 0x48  (128+72=200)
    uint8_t d[] = {0x81, 0x48};
    uint32_t c = 0;
    ASSERT_EQ(decodeMessageLength(d, c), 200u);
    ASSERT_EQ(c, 2u);
}

void test_decodeMessageLength_three_bytes() {
    // 0x81 0x80 0x00 -> (1<<14)|(0<<7)|0 = 16384
    uint8_t d[] = {0x81, 0x80, 0x00};
    uint32_t c = 0;
    ASSERT_EQ(decodeMessageLength(d, c), 16384u);
    ASSERT_EQ(c, 3u);
}

// -----------------------------------------------------------------------
// bytesToHex
// -----------------------------------------------------------------------

void test_bytesToHex_single()   { uint8_t d[]={0xAB};           ASSERT_EQ(bytesToHex(d,1), "AB"); }
void test_bytesToHex_multiple() { uint8_t d[]={0x01,0xAB,0xCD}; ASSERT_EQ(bytesToHex(d,3), "01 AB CD"); }
void test_bytesToHex_zeros()    { uint8_t d[]={0x00,0x00};       ASSERT_EQ(bytesToHex(d,2), "00 00"); }
void test_bytesToHex_empty()    {                                 ASSERT_EQ(bytesToHex(nullptr,0), ""); }

// -----------------------------------------------------------------------
// readUint32BE
// -----------------------------------------------------------------------

void test_readUint32BE_zero()    { uint8_t d[]={0,0,0,0};             ASSERT_EQ(readUint32BE(d), 0u); }
void test_readUint32BE_one()     { uint8_t d[]={0,0,0,1};             ASSERT_EQ(readUint32BE(d), 1u); }
void test_readUint32BE_max()     { uint8_t d[]={0xFF,0xFF,0xFF,0xFF}; ASSERT_EQ(readUint32BE(d), 0xFFFFFFFFu); }
void test_readUint32BE_known()   { uint8_t d[]={0x01,0x02,0x03,0x04}; ASSERT_EQ(readUint32BE(d), 0x01020304u); }
void test_readUint32BE_highbyte(){ uint8_t d[]={0x80,0,0,0};          ASSERT_EQ(readUint32BE(d), 0x80000000u); }

// -----------------------------------------------------------------------
// readUint16LE
// -----------------------------------------------------------------------

void test_readUint16LE_zero()      { uint8_t d[]={0x00,0x00}; ASSERT_EQ(readUint16LE(d), 0u); }
void test_readUint16LE_one()       { uint8_t d[]={0x01,0x00}; ASSERT_EQ(readUint16LE(d), 1u); }
void test_readUint16LE_max()       { uint8_t d[]={0xFF,0xFF}; ASSERT_EQ(readUint16LE(d), 0xFFFFu); }
void test_readUint16LE_byte_order(){ uint8_t d[]={0x01,0x02}; ASSERT_EQ(readUint16LE(d), 0x0201u); }
void test_readUint16LE_known()     { uint8_t d[]={0x0A,0x00}; ASSERT_EQ(readUint16LE(d), 10u); }

// -----------------------------------------------------------------------
// Header integration: 0x86
// -----------------------------------------------------------------------

void test_parse_0x86_header() {
    // Byte 0:      0x86
    // Bytes  1- 9: message time (BCD) -> 2013-10-17 23:05:17.901
    // Bytes 10-17: OMID
    // Bytes 18-21: micro second (BE) = 123456
    // Bytes 22-29: reserved (zero)
    // Bytes 30-31: channel ID (LE) = 42
    // Byte  32:    message length = 4
    uint8_t msg[37] = {};
    msg[0] = 0x86;
    uint8_t time[9] = {0x20,0x13,0x10,0x17,0x23,0x05,0x17,0x90,0x10};
    std::memcpy(msg+1, time, 9);
    msg[10]=0x01; msg[11]=0x02; msg[12]=0x03; msg[13]=0x04;
    msg[14]=0x05; msg[15]=0x06; msg[16]=0x07; msg[17]=0x08;
    msg[18]=0x00; msg[19]=0x01; msg[20]=0xE2; msg[21]=0x40; // 123456
    msg[30]=0x2A; msg[31]=0x00; // channel 42
    msg[32]=0x04; // length 4
    msg[33]=0xDE; msg[34]=0xAD; msg[35]=0xBE; msg[36]=0xEF;

    ASSERT_EQ(msg[0], 0x86);

    uint8_t mt[9]; std::memcpy(mt, msg+1, 9);
    ASSERT_EQ(decodeMessageTime(mt), "2013-10-17 23:05:17.901");

    uint16_t ch = readUint16LE(msg+30);
    ASSERT_EQ(ch, 42u);

    uint8_t us[4]; std::memcpy(us, msg+18, 4);
    ASSERT_EQ(readUint32BE(us), 123456u);

    uint32_t lenSz = 0;
    uint32_t len = decodeMessageLength(msg+32, lenSz);
    ASSERT_EQ(len, 4u);
    ASSERT_EQ(lenSz, 1u);
    ASSERT_EQ(32u + lenSz, 33u); // total header
}

// -----------------------------------------------------------------------
// Header integration: 0x84
// -----------------------------------------------------------------------

void test_parse_0x84_header() {
    uint8_t msg[34] = {};
    msg[0] = 0x84;
    uint8_t time[9] = {0x20,0x25,0x06,0x15,0x08,0x30,0x00,0x50,0x00};
    std::memcpy(msg+1, time, 9);
    msg[18]=0x00; msg[19]=0x00; msg[20]=0x03; msg[21]=0xE8; // micro=1000
    msg[30]=0x03; // length=3
    msg[31]=0x41; msg[32]=0x42; msg[33]=0x43;

    ASSERT_EQ(msg[0], 0x84);

    uint8_t mt[9]; std::memcpy(mt, msg+1, 9);
    ASSERT_EQ(decodeMessageTime(mt), "2025-06-15 08:30:00.500");

    uint8_t us[4]; std::memcpy(us, msg+18, 4);
    ASSERT_EQ(readUint32BE(us), 1000u);

    uint32_t lenSz = 0;
    uint32_t len = decodeMessageLength(msg+30, lenSz);
    ASSERT_EQ(len, 3u);
    ASSERT_EQ(30u + lenSz, 31u); // total header
}

// -----------------------------------------------------------------------
// Header integration: 0x82
// -----------------------------------------------------------------------

void test_parse_0x82_header() {
    uint8_t msg[21] = {};
    msg[0] = 0x82;
    uint8_t time[9] = {0x20,0x24,0x01,0x15,0x12,0x00,0x30,0x00,0x00};
    std::memcpy(msg+1, time, 9);
    std::memcpy(msg+10, "\x10\x20\x30\x40\x50\x60\x70\x80", 8);
    msg[18]=0x02; // length=2
    msg[19]=0xFF; msg[20]=0x00;

    ASSERT_EQ(msg[0], 0x82);

    uint8_t mt[9]; std::memcpy(mt, msg+1, 9);
    ASSERT_EQ(decodeMessageTime(mt), "2024-01-15 12:00:30.000");

    uint32_t lenSz = 0;
    uint32_t len = decodeMessageLength(msg+18, lenSz);
    ASSERT_EQ(len, 2u);
    ASSERT_EQ(18u + lenSz, 19u); // total header
}

// -----------------------------------------------------------------------
// Header integration: multi-byte length field
// -----------------------------------------------------------------------

void test_multibyte_length_in_0x86() {
    // length=200 encoded as 0x81 0x48
    uint8_t msg[234] = {};
    msg[0] = 0x86;
    msg[32] = 0x81;
    msg[33] = 0x48;

    uint32_t lenSz = 0;
    uint32_t len = decodeMessageLength(msg+32, lenSz);
    ASSERT_EQ(len, 200u);
    ASSERT_EQ(lenSz, 2u);
    ASSERT_EQ(32u + lenSz, 34u); // total header
}

// -----------------------------------------------------------------------
// MmapFile: write a tiny temp file and mmap it, verify data & size
// -----------------------------------------------------------------------

static std::string makeTempFile(const std::vector<uint8_t>& bytes) {
    std::string path = "/tmp/mpp_test_mmap_XXXXXX";
    int fd = mkstemp(path.data());
    if (fd < 0) throw std::runtime_error("mkstemp failed");
    write(fd, bytes.data(), bytes.size());
    close(fd);
    return path;
}

void test_MmapFile_size() {
    std::vector<uint8_t> data = {0x01,0x02,0x03,0x04,0x05};
    std::string path = makeTempFile(data);
    MmapFile mf;
    mf.mapping = boost::interprocess::file_mapping(path.c_str(), boost::interprocess::read_only);
    mf.region  = boost::interprocess::mapped_region(mf.mapping, boost::interprocess::read_only);
    ASSERT_EQ(mf.size(), 5u);
    unlink(path.c_str());
}

void test_MmapFile_data_pointer() {
    std::vector<uint8_t> data = {0xAA,0xBB,0xCC};
    std::string path = makeTempFile(data);
    MmapFile mf;
    mf.mapping = boost::interprocess::file_mapping(path.c_str(), boost::interprocess::read_only);
    mf.region  = boost::interprocess::mapped_region(mf.mapping, boost::interprocess::read_only);
    ASSERT_EQ(mf.data()[0], 0xAAu);
    ASSERT_EQ(mf.data()[1], 0xBBu);
    ASSERT_EQ(mf.data()[2], 0xCCu);
    unlink(path.c_str());
}

void test_MmapFile_sequential_access() {
    // Write a 256-byte ramp and read it back via mmap
    std::vector<uint8_t> data(256);
    for (int i = 0; i < 256; ++i) data[i] = static_cast<uint8_t>(i);
    std::string path = makeTempFile(data);
    MmapFile mf;
    mf.mapping = boost::interprocess::file_mapping(path.c_str(), boost::interprocess::read_only);
    mf.region  = boost::interprocess::mapped_region(mf.mapping, boost::interprocess::read_only);
    mf.region.advise(boost::interprocess::mapped_region::advice_sequential);
    for (size_t i = 0; i < 256; ++i)
        ASSERT_EQ(static_cast<int>(mf.data()[i]), static_cast<int>(i));
    unlink(path.c_str());
}

// -----------------------------------------------------------------------
// main
// -----------------------------------------------------------------------

int main() {
    std::cout << "==========================================" << std::endl;
    std::cout << "MPP Log Parser - Unit Tests" << std::endl;
    std::cout << "==========================================" << std::endl;

    std::cout << "\n--- bcdByteToStr ---" << std::endl;
    TEST(bcdByteToStr_zero);
    TEST(bcdByteToStr_typical);
    TEST(bcdByteToStr_boundary_nibbles);

    std::cout << "\n--- decodeMessageTime ---" << std::endl;
    TEST(decodeMessageTime_spec_example);
    TEST(decodeMessageTime_midnight);
    TEST(decodeMessageTime_end_of_day);
    TEST(decodeMessageTime_ms_variation);

    std::cout << "\n--- decodeMessageLength ---" << std::endl;
    TEST(decodeMessageLength_single_zero);
    TEST(decodeMessageLength_single_typical);
    TEST(decodeMessageLength_single_max);
    TEST(decodeMessageLength_two_bytes_128);
    TEST(decodeMessageLength_two_bytes_257);
    TEST(decodeMessageLength_two_bytes_200);
    TEST(decodeMessageLength_three_bytes);

    std::cout << "\n--- bytesToHex ---" << std::endl;
    TEST(bytesToHex_single);
    TEST(bytesToHex_multiple);
    TEST(bytesToHex_zeros);
    TEST(bytesToHex_empty);

    std::cout << "\n--- readUint32BE ---" << std::endl;
    TEST(readUint32BE_zero);
    TEST(readUint32BE_one);
    TEST(readUint32BE_max);
    TEST(readUint32BE_known);
    TEST(readUint32BE_highbyte);

    std::cout << "\n--- readUint16LE ---" << std::endl;
    TEST(readUint16LE_zero);
    TEST(readUint16LE_one);
    TEST(readUint16LE_max);
    TEST(readUint16LE_byte_order);
    TEST(readUint16LE_known);

    std::cout << "\n--- Header integration ---" << std::endl;
    TEST(parse_0x86_header);
    TEST(parse_0x84_header);
    TEST(parse_0x82_header);
    TEST(multibyte_length_in_0x86);

    std::cout << "\n--- MmapFile (boost::interprocess) ---" << std::endl;
    TEST(MmapFile_size);
    TEST(MmapFile_data_pointer);
    TEST(MmapFile_sequential_access);

    std::cout << "\n==========================================" << std::endl;
    std::cout << "Results: " << g_passed << " passed, "
              << g_failed  << " failed, "
              << (g_passed + g_failed) << " total" << std::endl;
    std::cout << "==========================================" << std::endl;

    return g_failed > 0 ? 1 : 0;
}
