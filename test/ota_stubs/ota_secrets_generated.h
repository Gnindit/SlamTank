#pragma once
namespace OtaSecrets {
#ifdef TEST_OTA_NO_AUTH
constexpr char arduino_password[] = "";
constexpr char web_user[] = "";
constexpr char web_password[] = "";
#else
constexpr char arduino_password[] = "test-arduino-password";
constexpr char web_user[] = "test-user";
constexpr char web_password[] = "test-web-password";
#endif
}
