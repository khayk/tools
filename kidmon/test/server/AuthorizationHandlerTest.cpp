#include <gtest/gtest.h>

#include "support/Helpers.h"

#include <kidmon/server/handler/AuthorizationHandler.h>

#include <nlohmann/json.hpp>

using namespace km;
using namespace km::test;

TEST(AuthorizationHandlerTest, FailedLoginKeepsAuthenticatedUsername)
{
    AuthorizationHandler handler;
    handler.setToken("token");

    const auto login = [&handler](const std::string& token, const std::string& user) {
        nlohmann::json answer;
        std::string error;
        handler.handle(nlohmann::json::parse(makeAuthMsg(token, user)), answer, error);
        return answer.value("authorized", false);
    };

    EXPECT_TRUE(login("token", "alice"));
    EXPECT_FALSE(login("wrong", "mallory"));
    EXPECT_EQ(handler.username(), "alice");
}
