#include "security/identity.h"

#include <mbedtls/asn1.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ecp.h>
#include <mbedtls/oid.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

#include <algorithm>
#include <cctype>
#include <ctime>
#include <stdexcept>

#include "link/bytes.h"

namespace vigil::security {
namespace {

constexpr char kSubject[] = "CN=Vigil camera";
constexpr int64_t kDay = 24 * 3600, kLifetime = 800 * kDay;  // browsers refuse more than 825 days
constexpr size_t kLargest = 2048;

void require(int result, const char* what) {
    if (result != 0) throw std::runtime_error(std::string("The certificate could not be made: ") + what);
}

std::string x509Time(int64_t seconds) {
    const auto time = static_cast<std::time_t>(seconds);
    std::tm utc{};
    gmtime_r(&time, &utc);
    char text[16];
    std::strftime(text, sizeof text, "%Y%m%d%H%M%S", &utc);
    return text;
}

struct Writer {
    mbedtls_x509write_cert context;
    Writer() { mbedtls_x509write_crt_init(&context); }
    ~Writer() { mbedtls_x509write_crt_free(&context); }
    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;
};

}  // namespace

struct Identity::Parts {
    mbedtls_x509_crt certificate;
    mbedtls_pk_context key;

    Parts() {
        randomSource();  // starts the cryptography that keys need
        mbedtls_x509_crt_init(&certificate);
        mbedtls_pk_init(&key);
    }
    ~Parts() {
        mbedtls_x509_crt_free(&certificate);
        mbedtls_pk_free(&key);
    }
    Parts(const Parts&) = delete;
    Parts& operator=(const Parts&) = delete;
};

Identity::Identity(std::unique_ptr<Parts> parts)
    : parts_(std::move(parts)),
      fingerprint_(sha256({reinterpret_cast<const char*>(parts_->certificate.raw.p), parts_->certificate.raw.len})) {}

Identity::~Identity() = default;
Identity::Identity(Identity&&) noexcept = default;
Identity& Identity::operator=(Identity&&) noexcept = default;

Identity Identity::create() {
    auto parts = std::make_unique<Parts>();
    auto* random = &randomSource();
    require(mbedtls_pk_setup(&parts->key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)), "key");
    require(mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(parts->key), mbedtls_ctr_drbg_random, random), "key");

    Writer writer;
    mbedtls_x509write_crt_set_version(&writer.context, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&writer.context, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&writer.context, &parts->key);
    mbedtls_x509write_crt_set_issuer_key(&writer.context, &parts->key);
    require(mbedtls_x509write_crt_set_subject_name(&writer.context, kSubject), "name");
    require(mbedtls_x509write_crt_set_issuer_name(&writer.context, kSubject), "name");
    auto serial = randomArray<std::array<uint8_t, 16>>();
    serial[0] = static_cast<uint8_t>((serial[0] & 0x7F) | 0x40);  // positive and never shorter
    require(mbedtls_x509write_crt_set_serial_raw(&writer.context, serial.data(), serial.size()), "serial number");
    const auto now = static_cast<int64_t>(std::time(nullptr));
    require(mbedtls_x509write_crt_set_validity(&writer.context, x509Time(now - kDay).c_str(), x509Time(now + kLifetime).c_str()), "dates");
    require(mbedtls_x509write_crt_set_basic_constraints(&writer.context, 0, -1), "constraints");
    require(mbedtls_x509write_crt_set_key_usage(&writer.context, MBEDTLS_X509_KU_DIGITAL_SIGNATURE), "key usage");

    mbedtls_asn1_sequence serverUse{};
    serverUse.buf.tag = MBEDTLS_ASN1_OID;
    serverUse.buf.p = reinterpret_cast<unsigned char*>(const_cast<char*>(MBEDTLS_OID_SERVER_AUTH));
    serverUse.buf.len = MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH);
    require(mbedtls_x509write_crt_set_ext_key_usage(&writer.context, &serverUse), "extended key usage");

    std::array<unsigned char, kLargest> der{};
    const int size = mbedtls_x509write_crt_der(&writer.context, der.data(), der.size(), mbedtls_ctr_drbg_random, random);
    require(size > 0 ? 0 : -1, "signature");
    // Mbed TLS writes to the end of the buffer.
    const auto length = static_cast<size_t>(size);
    require(mbedtls_x509_crt_parse_der(&parts->certificate, der.data() + der.size() - length, length), "reading it back");
    return Identity(std::move(parts));
}

Bytes Identity::toBytes() const {
    std::array<unsigned char, kLargest> der{};
    const int size = mbedtls_pk_write_key_der(&parts_->key, der.data(), der.size());
    require(size > 0 ? 0 : -1, "writing the key");
    const auto length = static_cast<size_t>(size);
    const auto& raw = parts_->certificate.raw;
    return link::ByteWriter()
        .number(static_cast<uint16_t>(length))
        .raw(der.data() + der.size() - length, length)
        .number(static_cast<uint16_t>(raw.len))
        .raw(raw.p, raw.len)
        .take();
}

std::optional<Identity> Identity::fromBytes(const Bytes& bytes) {
    link::ByteReader reader(bytes);
    const auto readPart = [&reader] {
        Bytes part(reader.number<uint16_t>());
        reader.raw(part.data(), part.size());
        return part;
    };
    const Bytes key = readPart(), certificate = readPart();
    if (!reader.finished()) return std::nullopt;
    auto parts = std::make_unique<Parts>();
    auto* random = &randomSource();
    if (mbedtls_pk_parse_key(&parts->key, key.data(), key.size(), nullptr, 0, mbedtls_ctr_drbg_random, random) != 0) return std::nullopt;
    if (mbedtls_x509_crt_parse_der(&parts->certificate, certificate.data(), certificate.size()) != 0) return std::nullopt;
    if (mbedtls_pk_check_pair(&parts->certificate.pk, &parts->key, mbedtls_ctr_drbg_random, random) != 0) return std::nullopt;
    return Identity(std::move(parts));
}

std::string Identity::readableFingerprint() const {
    std::string text;
    for (const uint8_t byte : fingerprint_) {
        if (!text.empty()) text += ':';
        text += toHex(&byte, 1);
    }
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

mbedtls_x509_crt* Identity::certificate() const { return &parts_->certificate; }
mbedtls_pk_context* Identity::key() const { return &parts_->key; }

}  // namespace vigil::security
