#include <iostream>
#include <fstream>
#include <vector>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <cstring>
#include <stdexcept>

#include <boost/asio.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/interprocess/file_mapping.hpp>
#include <boost/interprocess/mapped_region.hpp>
#include <sys/stat.h>

// MPP Feed Log File Format v1.4 - 0x86 Header Parser
// Header structure for Feed Log Type 0x86:
//   Offset  0 (1 byte):  Feed Log Type (0x86)
//   Offset  1 (9 bytes): Message Time (BCD encoded)
//   Offset 10 (8 bytes): OMID (unique message ID)
//   Offset 18 (4 bytes): Micro Second
//   Offset 22 (8 bytes): Reserved
//   Offset 30 (2 bytes): Channel ID (little endian)
//   Offset 32 (1+ bytes): Message Length (variable length, extension-bit encoded)

struct MppLogHeader {
    uint8_t  feedLogType;
    uint8_t  messageTime[9];   // BCD format
    uint8_t  omid[8];
    uint8_t  microSecond[4];
    uint8_t  reserved[8];
    uint16_t channelId;        // little endian
    uint32_t messageLength;
    uint32_t messageLengthFieldSize; // how many bytes the length field occupies
};

// Decode BCD byte to its two-digit decimal representation
std::string bcdByteToStr(uint8_t b) {
    char buf[3];
    buf[0] = '0' + ((b >> 4) & 0x0F);
    buf[1] = '0' + (b & 0x0F);
    buf[2] = '\0';
    return std::string(buf);
}

// Decode the 9-byte BCD Message Time field
// Format: YY YY MM DD HH MM SS ms ms
// Example: 20 13 10 17 23 05 17 90 10 -> 2013-10-17 23:05:17.901
std::string decodeMessageTime(const uint8_t time[9]) {
    std::string year = bcdByteToStr(time[0]) + bcdByteToStr(time[1]);
    std::string month = bcdByteToStr(time[2]);
    std::string day = bcdByteToStr(time[3]);
    std::string hour = bcdByteToStr(time[4]);
    std::string minute = bcdByteToStr(time[5]);
    std::string second = bcdByteToStr(time[6]);

    // Millisecond: 3 BCD nibbles from bytes 7 and 8 (4th nibble is padding)
    int ms_digit1 = (time[7] >> 4) & 0x0F;
    int ms_digit2 = time[7] & 0x0F;
    int ms_digit3 = (time[8] >> 4) & 0x0F;
    char ms_buf[4];
    ms_buf[0] = '0' + ms_digit1;
    ms_buf[1] = '0' + ms_digit2;
    ms_buf[2] = '0' + ms_digit3;
    ms_buf[3] = '\0';

    return year + "-" + month + "-" + day + " " +
           hour + ":" + minute + ":" + second + "." + ms_buf;
}

// Decode variable-length Message Length field
// The highest bit (extension bit) of each byte indicates if more bytes follow.
// Extension bit = 1: more bytes follow; Extension bit = 0: last byte.
// The actual length is formed by concatenating the lowest 7 bits of each byte.
uint32_t decodeMessageLength(const uint8_t* data, uint32_t& bytesConsumed) {
    uint32_t length = 0;
    bytesConsumed = 0;

    while (true) {
        uint8_t byte = data[bytesConsumed];
        uint8_t extensionBit = (byte >> 7) & 0x01;
        uint8_t valueBits = byte & 0x7F;

        length = (length << 7) | valueBits;
        bytesConsumed++;

        if (extensionBit == 0) {
            // This is the last byte
            break;
        }
    }

    return length;
}

// Format bytes as hex string
std::string bytesToHex(const uint8_t* data, size_t len) {
    std::ostringstream oss;
    for (size_t i = 0; i < len; i++) {
        if (i > 0) oss << " ";
        oss << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
            << static_cast<int>(data[i]);
    }
    return oss.str();
}

// Print a hex dump of data (16 bytes per line, with ASCII on the right)
void printHexDump(std::ostream& out, const uint8_t* data, size_t len, size_t baseOffset = 0) {
    for (size_t i = 0; i < len; i += 16) {
        // Print offset
        out << "    " << std::hex << std::setw(8) << std::setfill('0')
            << (baseOffset + i) << ": ";

        // Print hex bytes
        for (size_t j = 0; j < 16; j++) {
            if (i + j < len) {
                out << std::hex << std::setw(2) << std::setfill('0')
                    << static_cast<int>(data[i + j]);
            } else {
                out << "  ";
            }
            if (j % 2 == 1) out << " ";
        }

        out << " ";

        // Print ASCII
        for (size_t j = 0; j < 16 && (i + j) < len; j++) {
            uint8_t c = data[i + j];
            if (c >= 0x20 && c <= 0x7E) {
                out << static_cast<char>(c);
            } else {
                out << '.';
            }
        }
        out << std::dec << std::endl;
    }
}

// Decode uint32 from 4 big-endian bytes
uint32_t readUint32BE(const uint8_t* data) {
    return (static_cast<uint32_t>(data[0]) << 24) |
           (static_cast<uint32_t>(data[1]) << 16) |
           (static_cast<uint32_t>(data[2]) << 8)  |
           static_cast<uint32_t>(data[3]);
}

// Decode uint16 from 2 little-endian bytes
uint16_t readUint16LE(const uint8_t* data) {
    return static_cast<uint16_t>(data[0]) |
           (static_cast<uint16_t>(data[1]) << 8);
}

// Zero-copy file access via boost::interprocess mmap, wrapped for Asio coroutine
struct MmapFile {
    boost::interprocess::file_mapping  mapping;
    boost::interprocess::mapped_region region;

    const uint8_t* data() const {
        return static_cast<const uint8_t*>(region.get_address());
    }
    size_t size() const { return region.get_size(); }
};

// C++20 Coroutine: mmap file for zero-copy access via Boost.Asio
boost::asio::awaitable<MmapFile>
async_mmap_file(const std::string& filename) {
    co_await boost::asio::post(boost::asio::use_awaitable);

    boost::interprocess::file_mapping fmap(filename.c_str(), boost::interprocess::read_only);
    boost::interprocess::mapped_region region(fmap, boost::interprocess::read_only);

    // Hint kernel for sequential read-ahead
    region.advise(boost::interprocess::mapped_region::advice_sequential);

    co_return MmapFile{std::move(fmap), std::move(region)};
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <log_file> [output_file]" << std::endl;
        return 1;
    }

    std::string filename = argv[1];
    std::string outputFilename;
    if (argc >= 3) {
        outputFilename = argv[2];
    }

    // Validate file exists; allow up to 3 retries
    for (int attempt = 1; attempt <= 3; ++attempt) {
        struct stat st;
        if (::stat(filename.c_str(), &st) == 0) {
            break; // file found
        }
        std::cerr << "Error: File not found: " << filename << std::endl;
        if (attempt == 3) {
            std::cerr << "Failed after 3 attempts. Exiting." << std::endl;
            return 1;
        }
        std::cerr << "Please enter a valid file path (attempt " << (attempt + 1) << "/3): ";
        if (!std::getline(std::cin, filename) || filename.empty()) {
            std::cerr << "No input received. Exiting." << std::endl;
            return 1;
        }
    }

    // Launch coroutine: mmap file for zero-copy access via Boost.Asio + C++20 co_await
    boost::asio::io_context io;

    MmapFile mappedFile;
    bool readSuccess = false;

    boost::asio::co_spawn(io,
        async_mmap_file(filename),
        [&](std::exception_ptr ep, MmapFile result) {
            if (!ep) {
                mappedFile = std::move(result);
                readSuccess = true;
            } else {
                try { std::rethrow_exception(ep); }
                catch (const std::exception& e) {
                    std::cerr << "Error: " << e.what() << std::endl;
                }
            }
        }
    );

    io.run();

    if (!readSuccess) {
        return 1;
    }

    const uint8_t* fileData = mappedFile.data();
    size_t fileSize = mappedFile.size();

    // Set up output stream: file or console
    std::ofstream outFile;
    if (!outputFilename.empty()) {
        outFile.open(outputFilename);
        if (!outFile.is_open()) {
            std::cerr << "Error: Cannot open output file: " << outputFilename << std::endl;
            return 1;
        }
    }
    std::ostream& out = outFile.is_open() ? outFile : std::cout;

    out << "==============================================================" << std::endl;
    out << "MPP Feed Log File Parser (Format v1.4)" << std::endl;
    out << "File: " << filename << std::endl;
    out << "File Size: " << std::dec << fileSize << " bytes" << std::endl;
    out << "==============================================================" << std::endl;

    size_t offset = 0;
    int messageIndex = 0;

    while (offset < fileSize) {
        messageIndex++;

        // Check minimum header size (at least 33 bytes for 0x86 header)
        if (offset + 33 > fileSize) {
            std::cerr << "Error: Insufficient data for header at offset 0x"
                      << std::hex << offset << std::endl;
            break;
        }

        const uint8_t* msgPtr = fileData + offset;

        // Parse header
        MppLogHeader header;
        header.feedLogType = msgPtr[0];

        // Verify feed log type
        if (header.feedLogType != 0x86 && header.feedLogType != 0x84 && header.feedLogType != 0x82) {
            std::cerr << "Error: Unknown feed log type 0x"
                      << std::hex << std::setw(2) << std::setfill('0')
                      << static_cast<int>(header.feedLogType)
                      << " at offset 0x" << offset << std::endl;
            break;
        }

        size_t headerFixedSize = 0;

        if (header.feedLogType == 0x86) {
            headerFixedSize = 32; // up to (not including) Message Length

            std::memcpy(header.messageTime, msgPtr + 1, 9);
            std::memcpy(header.omid, msgPtr + 10, 8);
            std::memcpy(header.microSecond, msgPtr + 18, 4);
            std::memcpy(header.reserved, msgPtr + 22, 8);
            header.channelId = readUint16LE(msgPtr + 30);

            uint32_t lenFieldSize = 0;
            header.messageLength = decodeMessageLength(msgPtr + 32, lenFieldSize);
            header.messageLengthFieldSize = lenFieldSize;

        } else if (header.feedLogType == 0x84) {
            headerFixedSize = 30;

            std::memcpy(header.messageTime, msgPtr + 1, 9);
            std::memcpy(header.omid, msgPtr + 10, 8);
            std::memcpy(header.microSecond, msgPtr + 18, 4);
            std::memcpy(header.reserved, msgPtr + 22, 8);
            header.channelId = 0;

            uint32_t lenFieldSize = 0;
            header.messageLength = decodeMessageLength(msgPtr + 30, lenFieldSize);
            header.messageLengthFieldSize = lenFieldSize;

        } else { // 0x82
            headerFixedSize = 18;

            std::memcpy(header.messageTime, msgPtr + 1, 9);
            std::memcpy(header.omid, msgPtr + 10, 8);
            std::memset(header.microSecond, 0, 4);
            std::memset(header.reserved, 0, 8);
            header.channelId = 0;

            uint32_t lenFieldSize = 0;
            header.messageLength = decodeMessageLength(msgPtr + 18, lenFieldSize);
            header.messageLengthFieldSize = lenFieldSize;
        }

        size_t totalHeaderSize = headerFixedSize + header.messageLengthFieldSize;
        size_t dataOffset = offset + totalHeaderSize;
        size_t totalMessageSize = totalHeaderSize + header.messageLength;

        // Print message header info
        out << std::endl;
        out << "--------------------------------------------------------------" << std::endl;
        out << "Message #" << std::dec << messageIndex << std::endl;
        out << "--------------------------------------------------------------" << std::endl;
        out << "  Offset in file     : 0x" << std::hex << std::setw(8) << std::setfill('0') << offset << std::endl;
        out << "  Feed Log Type      : 0x" << std::hex << std::setw(2) << std::setfill('0')
            << static_cast<int>(header.feedLogType) << std::endl;
        out << "  Message Time       : " << decodeMessageTime(header.messageTime)
            << "  [" << bytesToHex(header.messageTime, 9) << "]" << std::endl;
        out << "  OMID               : " << bytesToHex(header.omid, 8) << std::endl;

        uint32_t microSec = readUint32BE(header.microSecond);
        out << "  Micro Second       : " << std::dec << microSec
            << "  (0." << std::setw(6) << std::setfill('0') << microSec << " sec)"
            << "  [" << bytesToHex(header.microSecond, 4) << "]" << std::endl;
        out << "  Reserved           : " << bytesToHex(header.reserved, 8) << std::endl;

        if (header.feedLogType == 0x86) {
            out << "  Channel ID         : " << std::dec << header.channelId
                << "  (0x" << std::hex << std::setw(4) << std::setfill('0') << header.channelId << ")" << std::endl;
        }

        out << "  Message Length     : " << std::dec << header.messageLength << " bytes"
            << "  (length field: " << header.messageLengthFieldSize << " byte(s)"
            << "  [" << bytesToHex(msgPtr + headerFixedSize, header.messageLengthFieldSize) << "])" << std::endl;
        out << "  Total Header Size  : " << std::dec << totalHeaderSize << " bytes" << std::endl;

        // Print raw data
        out << std::endl;
        out << "  --- Raw Feed Data (" << std::dec << header.messageLength << " bytes) ---" << std::endl;

        if (dataOffset + header.messageLength > fileSize) {
            std::cerr << "  Warning: Raw data extends beyond file end!" << std::endl;
            size_t available = fileSize - dataOffset;
            printHexDump(out, fileData + dataOffset, available, dataOffset);
            break;
        } else {
            printHexDump(out, fileData + dataOffset, header.messageLength, dataOffset);
        }

        // Move to next message
        offset += totalMessageSize;
    }

    out << std::endl;
    out << "==============================================================" << std::endl;
    out << "Total messages parsed: " << std::dec << messageIndex << std::endl;
    out << "==============================================================" << std::endl;

    if (outFile.is_open()) {
        outFile.close();
        std::cout << "Output written to: " << outputFilename << std::endl;
    }

    return 0;
}
