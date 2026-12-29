#include "test.h"
#include <cstring>
#include <initializer_list>

#define CONFIG_ZEPHCORE_REMOTE_FULL_CLI 1
#define CONFIG_ZEPHCORE_UI_BUZZER 1
#define CONFIG_BT 1
#define UI_STEP_COUNTER 1
#define ZEPHCORE_FALL_DETECTOR 1
#define DT_HAS_COMPAT_STATUS_OKAY(x) 1
#include <CompanionCLIHelp.h>

TEST(remote_full_cli, "UNIT-CLI-REMOTE-FULL", "The full remote CLI refuses a short list only") {
	for (const char *command : {"start dfu", "erase", "set prv.key", "set prv.key 00", "set ble.name",
				    "set ble.name X", "get prv.key", "set freq 869.525",
				    "set radio 869.525,125,9,5", "offgrid on", "offgrid off", "set repeat on",
				    "tempradio 869.525,125,9,5,10"}) {
		CHECK(!companion_remote_cli_command_allowed(command));
	}
	for (const char *command : {"start ota", "poweroff", "shutdown", "get ble.name", "get freq", "get radio", "offgrid",
				    "set name X", "set pin 123456", "set radio.rxgain 1", "set radio.fem.rxgain 1", "set tx 10",
				    "wp save 2 Base", "nav start", "set tracking.interval 10",
				    "set tracking.group.key 00", "set geo.radius 3000", "autoshutdown off"}) {
		CHECK(companion_remote_cli_command_allowed(command));
	}
	for (const char *group : {"help", "help id", "help rf", "help rf.adv", "help cad", "help advert", "help flood",
				  "help gps", "help nav", "help tracking", "help geo", "help sos", "help alerts",
				  "help extra", "help ui", "help clock", "help power", "help stat", "help sys"}) {
		const char *help = companion_remote_cli_help(group);

		CHECK(help != nullptr && std::strlen(help) <= 158);
	}
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "start ota") != nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "start dfu") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help sys"), "erase") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help extra"), "offgrid [on|off]") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help id"), "prv.key") == nullptr);
	CHECK(std::strstr(companion_remote_cli_help("help id"), "get/set ble.name") == nullptr);
}
