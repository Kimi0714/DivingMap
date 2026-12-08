/**
 * @file storage_test.cpp
 * @brief Unit tests for object storage: SigV4 URI encoding and presigning, image types, photo object keys and
 *        presigned upload/download URLs.
 */
#include <chrono>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "storage/object_storage.h"
#include "storage/sigv4.h"

using namespace std::chrono_literals;
namespace sigv4 = divingmap::sigv4;

TEST_CASE("URI 编码只保留非保留字符") {
    CHECK(sigv4::uri_encode("AZaz09-_.~", true) == "AZaz09-_.~");
    CHECK(sigv4::uri_encode("a b/c", true) == "a%20b%2Fc");
    CHECK(sigv4::uri_encode("a b/c", false) == "a%20b/c");
    CHECK(sigv4::uri_encode("潜", true) == "%E6%BD%9C");
    CHECK(sigv4::uri_encode("a+b=c&d", true) == "a%2Bb%3Dc%26d");
}

TEST_CASE("预签名结果与 AWS 文档里的官方示例一致") {
    // https://docs.aws.amazon.com/AmazonS3/latest/API/sigv4-query-string-auth.html
    // The example: at 2013-05-24 00:00:00 UTC, presign a GET for test.txt in examplebucket that is valid for
    // 24 hours.
    const std::chrono::sys_seconds time = std::chrono::sys_days{std::chrono::year{2013} / 5 / 24};

    const std::string query = sigv4::presigned_query(sigv4::presign_request{
        .method = "GET",
        .host = "examplebucket.s3.amazonaws.com",
        .path = "/test.txt",
        .region = "us-east-1",
        .access_key = "AKIAIOSFODNN7EXAMPLE",
        .secret_key = "wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY",
        .expires = 24h,
        .time = time,
    });

    CHECK(query ==
          "X-Amz-Algorithm=AWS4-HMAC-SHA256"
          "&X-Amz-Credential=AKIAIOSFODNN7EXAMPLE%2F20130524%2Fus-east-1%2Fs3%2Faws4_request"
          "&X-Amz-Date=20130524T000000Z"
          "&X-Amz-Expires=86400"
          "&X-Amz-SignedHeaders=host"
          "&X-Amz-Signature=aeeed9bbccd4d02ee5c0109b86d86835f995330da4c265957d157751f604d404");
}

TEST_CASE("识别允许上传的图片类型") {
    CHECK(divingmap::image_type_from_mime("image/jpeg") == divingmap::image_type::jpeg);
    CHECK(divingmap::image_type_from_mime("image/png") == divingmap::image_type::png);
    CHECK(divingmap::image_type_from_mime("image/webp") == divingmap::image_type::webp);
    CHECK_FALSE(divingmap::image_type_from_mime("image/gif").has_value());
    CHECK_FALSE(divingmap::image_type_from_mime("text/html").has_value());
    CHECK_FALSE(divingmap::image_type_from_mime("").has_value());
}

TEST_CASE("生成的对象键属于对应的用户且每次不同") {
    const std::string key = divingmap::new_photo_key(42, divingmap::image_type::jpeg);

    CHECK(key.starts_with("photos/42/"));
    CHECK(key.ends_with(".jpg"));
    CHECK(divingmap::is_photo_key_of(key, 42));
    CHECK(key != divingmap::new_photo_key(42, divingmap::image_type::jpeg));
}

TEST_CASE("拒绝别人的或格式不对的对象键") {
    const std::string key = divingmap::new_photo_key(42, divingmap::image_type::png);

    CHECK_FALSE(divingmap::is_photo_key_of(key, 4));
    CHECK_FALSE(divingmap::is_photo_key_of(key, 420));

    for (const char* bad : {"", "photos/42/", "photos/42/short.jpg", "photos/42/0123456789abcdef0123456789abcdef",
                            "photos/42/0123456789abcdef0123456789abcdef.gif",
                            "photos/42/0123456789ABCDEF0123456789ABCDEF.jpg",
                            "photos/42/../7/0123456789abcdef0123456789ab.jpg",
                            "photos/42/0123456789abcdef0123456789abcdef.jpg/x",
                            "other/42/0123456789abcdef0123456789abcdef.jpg"}) {
        INFO("key: " << bad);
        CHECK_FALSE(divingmap::is_photo_key_of(bad, 42));
    }
}

TEST_CASE("上传和下载地址指向配置的存储和桶") {
    const divingmap::object_storage storage{divingmap::storage_config{
        .endpoint = "http://localhost:9000",
        .region = "us-east-1",
        .bucket = "divingmap",
        .access_key = "test-access",
        .secret_key = "test-secret",
    }};
    const std::string key = "photos/1/0123456789abcdef0123456789abcdef.jpg";

    const std::string upload = storage.upload_url(key);
    const std::string download = storage.download_url(key);

    CHECK(upload.starts_with("http://localhost:9000/divingmap/photos/1/0123456789abcdef0123456789abcdef.jpg?"));
    CHECK(upload.find("X-Amz-Expires=600") != std::string::npos);
    CHECK(download.find("X-Amz-Expires=3600") != std::string::npos);
    // Different methods give different signatures: an upload URL cannot be used for downloading and vice versa.
    CHECK(upload.substr(upload.rfind('=')) != download.substr(download.rfind('=')));
    // The secret key itself never appears in the URL.
    CHECK(upload.find("test-secret") == std::string::npos);
}
