#pragma once

#include <string>
#include <filesystem>
#include <functional>
#include <limits>
#include <cstdint>
#include <span>

namespace fs = std::filesystem;

namespace core::crypto {

/**
 * @brief Fill @p out with cryptographically secure random bytes.
 *
 * Backed by the platform CSPRNG (OpenSSL RAND_bytes). Suitable for generating
 * secrets such as authorization tokens, unlike std::rand.
 *
 * @param out  Destination buffer; exactly out.size() bytes are written.
 * @throws std::runtime_error if the CSPRNG fails to produce randomness.
 */
void randomBytes(std::span<unsigned char> out);

/**
 * @brief Convenience overload returning @p count secure random bytes.
 */
std::string randomBytes(size_t count);

/**
 * @brief Calculate SHA256 on the given data.
 *
 * @param data The data to calculate sha256 on it.
 *
 * @return SHA256 of the data
 */
void sha256(std::string_view data, std::string& out);


/**
 * @brief Convenience function, see sha256 with 2 arguments
 */
std::string sha256(std::string_view data);


/**
 * @brief Calculate MD5 on the given data.
 *
 * @param data The data to calculate MD5 on it.
 *
 * @return MD5 of the data
 */
void md5(std::string_view data, std::string& out);


/**
 * @brief Convenience function, see MD5 with 2 arguments
 */
std::string md5(std::string_view data);


/// Receives the number of bytes read since the previous call.
using BytesReadCallback = std::function<void(size_t)>;

/**
 * @brief Calculate SHA256 of the file, or of its first @p maxBytes bytes.
 *
 * A limited hash is useful as a cheap screening: differing files usually differ
 * within their first few kilobytes, so a prefix hash rules them out without reading
 * the whole (potentially multi-gigabyte) file.
 *
 * @param file     The path to the file.
 * @param maxBytes Maximum number of leading bytes to hash, the whole file by default.
 * @param onRead   Optional, called after each chunk is hashed.
 *
 * @return SHA256 of the file or its prefix.
 */
std::string fileSha256(
    const fs::path& file,
    std::uintmax_t maxBytes = std::numeric_limits<std::uintmax_t>::max(),
    const BytesReadCallback& onRead = {});


/**
 * @brief Convert byte sequence into a base64 sequence
 *
 * @param byteSeq    byte sequence to be encoded
 * @param base64Seq  output base64 sequence, output is automatically resized
 *                    to the needed length
 */
void encodeBase64(std::string_view byteSeq, std::string& base64Seq);


/**
 * @brief Convenience function, see encodeBase64 with 2 arguments
 */
std::string encodeBase64(std::string_view byteSeq);


/**
 * @brief Convert base64 sequence back to byte sequence
 *
 * @param base64Seq  base64 sequence to be decoded
 * @param byteSeq    output byte sequence, output is automatically resized
 *                    to the needed length
 */
void decodeBase64(const std::string& base64Seq, std::string& byteSeq);


/**
 * @brief Convenience function, see decodeBase64 with 2 arguments
 */
std::string decodeBase64(const std::string& base64Seq);

} // namespace core::crypto