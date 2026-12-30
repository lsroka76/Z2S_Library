#ifndef USE_SUPLA_WEB_SERVER

#include <z2s_littlefs_config.h>
#include <cstdarg>

#include <esp_partition.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "multi_heap.h"

#include <ZigbeeGateway.h>

#include "z2s_web_gui.h"
#include "z2s_link_web_gui.h"
#include "z2s_auth.h"
#include "z2s_telnet_server.h"
#include "z2s_devices_database.h"
#include "z2s_devices_table.h"
#include "z2s_device_tuya_custom_cluster.h"
#include "z2s_device_virtual_relay.h"
#include "z2s_device_local_action_handler.h"
#include "z2s_device_electricity_meter.h"
#include <Z2S_control/Z2S_rgbcct_interface.h>
#include "TuyaDatapoints.h"

#include "z2s_version_info.h"
#include "z2s_little_fs.h"
#include "task_info.h"

#include <SuplaDevice.h>
#include <supla/storage/littlefs_config.h>
#include <supla/storage/storage.h>
#include <supla/network/network.h>

#include <supla/device/register_device.h>
#include <supla/version.h>
#include <supla/clock/clock.h>

#include <Z2S_solar.h>

#include "web_gui_templates.h"
#include "z2s_web_assets.h"

#include "z2s_lua_web_gui.h"
#include "z2s_channels_export.h"
#include "z2s_diag.h"
#include "z2s_suplan.h"
#include "z2s_restart_info.h"

#if defined(USE_TFT_DISPLAY)
#include "src/tft/tft_web.h"   // TFT: "TFT Display" tab + /tft editor routes
#endif
#if Z2S_ENABLE_LUA
  #include "z2s_lua_engine.h"
#endif

ESPAsyncHTTPUpdateServer updateServer;

extern multi_heap_handle_t _z2s_custom_heap;

extern bool force_leave_global_flag;

extern int8_t _enable_gui_on_start;
extern int32_t _gui_build_flags;
extern int32_t _gui_start_delay;

extern uint8_t _force_config_on_start;

extern uint8_t _rebuild_Supla_channels_on_start;
extern uint8_t _use_new_at_model;
extern uint8_t _enable_cloud_ota;
extern uint32_t _auto_connection_reset_timeout;
extern bool _zigbee_ncp_disabled;
extern int32_t _status_led_pin;
extern int8_t _status_led_type;
extern int32_t _ncp_pin_tx;
extern int32_t _ncp_pin_rx;
extern int8_t _c6_antenna;
extern int8_t _c6_led_type;
extern int32_t _c6_led_pin;
extern int8_t _c6_led_traffic;

extern uint8_t _z2s_security_level;

extern void disableZ2SNotifications();

static volatile bool GUIstarted = false;
static volatile bool GUIbuilt = false;

//UI handles

//uint16_t gui_cmd_hidden_label;
uint16_t gui_cmd_hidden_response_number;

uint16_t gateway_general_info;
uint16_t gateway_memory_info;
#define GATEWAY_STATUS_SIZE 1472  // "Status" panel text
uint16_t enable_gui_switcher;
uint16_t force_config_switcher;
uint16_t gui_start_delay_number;
uint16_t auto_connection_reset_timeout_number;
uint16_t gateway_mdns_name_text;
uint16_t gateway_mdns_name_info_label;
static const char gateway_mdns_name_hint[] =
  "Max. 11 bytes (Polish letters take 2), no spaces or dots.";
uint16_t gateway_extra_host_text;
uint16_t identity_guid_text, identity_authkey_text, identity_confirm_text;
uint16_t password_text, password_repeat_text, password_info_label;
uint16_t telnet_switcher;
uint16_t identity_result_label;
uint16_t gateway_solar_location_text;
#if Z2S_DIAG_ENABLED
uint16_t diag_status_label, diag_hours_selector;
#endif
uint16_t use_new_at_model_switcher;
uint16_t zigbee_ncp_disabled_switcher;
uint16_t status_led_type_selector;
uint16_t status_led_pin_number;
uint16_t status_led_info_label;
uint16_t ncp_pin_tx_number;
uint16_t ncp_pin_rx_number;
uint16_t ncp_pins_info_label;
uint16_t c6_antenna_selector;
uint16_t c6_led_type_selector;
uint16_t c6_led_pin_number;
uint16_t c6_led_traffic_switcher;
uint16_t c6_board_info_label;

uint16_t wifi_ssid_text;
uint16_t wifi_pass_text;
uint16_t Supla_server;
uint16_t Supla_email;
uint16_t Supla_skip_certificate_switcher;
uint16_t save_button;
uint16_t save_label;

uint16_t pairing_mode_switcher = 0xFFFF;
uint16_t zigbee_tx_power_number;
uint16_t zigbee_primary_channel_text;
uint16_t zigbee_primary_channel_label;
uint16_t zigbee_last_binding_result_label;
uint16_t zigbee_installation_code_str;
uint16_t zigbee_installation_code_ieee_address;
uint16_t factory_reset_switcher;
uint16_t factory_reset_label;

uint16_t devicestab;
uint16_t device_selector = 0xFFFF;
uint16_t zb_device_info_label;
uint16_t device_status_label;
uint16_t device_name_text;
uint16_t device_name_save_button;

uint16_t battery_panel_label;
uint16_t battery_voltage_min_number;
uint16_t battery_voltage_max_number;
uint16_t battery_voltage_min_save_button;
uint16_t battery_voltage_max_save_button;
uint16_t disable_battery_percentage_msg_switcher;
uint16_t disable_battery_voltage_msg_switcher;

uint16_t getswbuild_button;
uint16_t getrssi_button;
uint16_t swbuildlabel;
uint16_t rssilabel;

enum clusters_attributes_controls {

	clusters_attributes_tab,
	clusters_attributes_device_selector,
	clusters_attributes_device_info_label,
	device_endpoint_number,
	device_cluster_selector,
	device_attribute_id_text,
	device_read_attribute_label,
	device_attribute_id_selector,
	device_attribute_type_selector,
	device_attribute_value_selector,
	device_attribute_size_number,
	device_config_min_number,
	device_config_max_number,
	device_config_delta_number,
	device_attribute_value_text,
	device_async_switcher,
	device_read_attribute_button,
	device_write_attribute_button,
	device_read_config_button,
	device_write_config_button,
	device_custom_command_button,
	manufacturer_code_switcher,
	manufacturer_code_selector,
	device_Tuya_payload_label,
	device_bind_button,
	device_bind_2_button,
	device_last_enum_position
};

uint16_t clusters_attributes_table[device_last_enum_position];

uint16_t remove_device_and_channels_button;
uint16_t remove_all_devices_button;
uint16_t start_zigbee_ota_button;
uint16_t zigbee_ota_status_label;

uint16_t channel_selector = 0xFFFF;
uint16_t channel_status_label;
uint16_t zb_channel_info_label;
uint16_t zb_channel_timings_label;
uint16_t zb_channel_flags_label;
uint16_t zb_channel_params_label;
uint16_t channel_name_text;
uint16_t channel_name_save_button;
uint16_t local_channel_function_selector = 0xFFFF;
uint16_t disable_channel_notifications_switcher;
uint16_t trv_auto_to_schedule_switcher;
uint16_t trv_auto_to_schedule_manual_switcher;
uint16_t trv_fixed_calibration_switcher;
uint16_t trv_cooperative_childlock_switcher;
uint16_t set_sorwns_on_start_switcher;
uint16_t enable_resend_temperature_switcher;
uint16_t skip_subdevice_registation_switcher;
uint16_t em_sw_reverse_energy_switcher;
uint16_t rgbcct_invert_ct_switcher;
uint16_t rgbcct_dim_stops_at_min_switcher;
uint16_t param_1_text;
uint16_t param_1_desc_label;
uint16_t param_1_save_button;
uint16_t param_2_text;
uint16_t param_2_desc_label;
uint16_t param_2_save_button;
uint16_t param_3_number;
uint16_t param_3_desc_label;
uint16_t param_3_save_button;
uint16_t param_4_number;
uint16_t param_4_desc_label;
uint16_t param_4_save_button;
uint16_t keepalive_number;
uint16_t timeout_number;
uint16_t refresh_number;
uint16_t keepalive_save_button;
uint16_t timeout_save_button;
uint16_t refresh_save_button;
uint16_t remove_channel_button;
uint16_t lah_status_label;
static uint16_t lah_panel;
static uint16_t onewire_pin_number;

uint16_t advanced_device_selector = 0xFFFF;
uint16_t advanced_device_info_label;

uint16_t valve_program_selector;
uint16_t valve_cycles_number;
uint16_t valve_worktime_number;
uint16_t valve_volume_number;
uint16_t valve_pause_number;
uint16_t save_program_button;
uint16_t load_program_button;
uint16_t start_program_button;
uint16_t stop_program_button;
uint16_t send_program_button;
uint16_t send_program_2_button;
uint16_t valve_info_label;

uint16_t gas_alarm_ringtone_selector;
uint16_t gas_alarm_time_number;
uint16_t gas_alarm_ringtone_button;
uint16_t gas_alarm_time_button;
uint16_t gas_alarm_self_test_button;
uint16_t gas_alarm_silence_button;
uint16_t gas_alarm_info_label;
uint16_t gas_alarm_Tuya_payload_label;

uint16_t moes_alarm_melody_selector;
uint16_t moes_alarm_duration_number;
uint16_t moes_alarm_volume_number;
uint16_t moes_alarm_melody_button;
uint16_t moes_alarm_duration_button;
uint16_t moes_alarm_volume_button;
uint16_t moes_alarm_info_label;
uint16_t moes_alarm_Tuya_payload_label;

enum Tuya_devices_tab_controls {

	Tuya_device_selector,
	Tuya_datapoint_id_selector,
	Tuya_datapoint_id_number,
	Tuya_datapoint_type_selector,
	Tuya_datapoint_length_number,
	Tuya_datapoint_value_number,
	Tuya_datapoint_description_label,
	Tuya_device_info_label,
	Tuya_device_cmd_result_label,
	Tuya_device_payload_label,
	Tuya_device_data_request_button,
	Tuya_device_data_query_button,
	Tuya_device_last_enum_position
};

uint16_t Tuya_devices_tab_controls_table[Tuya_device_last_enum_position];

uint16_t actions_table_label_2;

uint16_t action_details_label;
uint16_t action_enabled_switcher;
uint16_t action_name_text;
uint16_t action_description_text;
uint16_t action_source_channel_selector = 0xFFFF;
uint16_t action_destination_channel_selector = 0xFFFF;
uint16_t action_event_selector = 0xFFFF;
uint16_t action_action_selector = 0xFFFF;
uint16_t action_subaction_number;
uint16_t action_condition_threshold_1_number;
uint16_t action_condition_threshold_2_number;
uint16_t action_save_button;
uint16_t action_cancel_button;
uint16_t action_edit_button;
uint16_t action_new_button;
uint16_t action_copy_button;
uint16_t action_remove_button;
uint16_t action_chain_button;
uint16_t action_state_label;

uint16_t sb_channel_selector = 0xFFFF;
uint16_t sb_device_id_text;
uint16_t sb_token_text;
uint16_t sb_json_payload_text;
uint16_t sb_json_payload_2_text;
uint16_t sb_status_label;

uint16_t pushover_api_token_text;
uint16_t pushover_user_token_text;
uint16_t pushover_messages_table_label = 0xFFFF;
uint16_t pushover_message_details_label;
uint16_t pushover_message_name_text;
uint16_t pushover_message_text_text;
uint16_t pushover_message_help_label;

uint16_t pushover_message_save_button;
uint16_t pushover_message_cancel_button;
uint16_t pushover_message_edit_button;
uint16_t pushover_message_new_button;
uint16_t pushover_message_copy_button;
uint16_t pushover_message_remove_button;
uint16_t pushover_message_state_label;

/*uint16_t pushover_message_first_button;
uint16_t pushover_message_next_button;
uint16_t pushover_message_prev_button;
uint16_t pushover_message_last_button;

uint16_t pushover_message_subaction_label;
uint16_t pushover_message_save_button;
uint16_t pushover_message_cancel_button;
uint16_t pushover_message_edit_button;
uint16_t pushover_message_new_button;
uint16_t pushover_message_copy_button;
uint16_t pushover_message_remove_button;
uint16_t pushover_message_state_label;*/

uint16_t ir_device_selector = 0xFFFF;
uint16_t ir_device_info_label;
uint16_t ir_codes_table_label;

uint16_t ir_code_new_button;
uint16_t ir_code_edit_button;
uint16_t ir_code_copy_button;
uint16_t ir_code_save_button;
uint16_t ir_code_cancel_button;
uint16_t ir_code_remove_button;
uint16_t ir_code_learn_button;
uint16_t ir_code_send_button;
uint16_t ir_code_state_label;

uint16_t ir_code_details_label;
uint16_t ir_code_name_text;
uint16_t ir_code_base64_text;


volatile bool data_ready = false;


/*****************************************************************************/

//static constexpr size_t SHARED_JSON_BUFFER_SIZE = 2048;
//static char shared_json_buffer[SHARED_JSON_BUFFER_SIZE];

#if Z2S_USE_PSRAM
  // S3: one zero-filled PSRAM block per call, freed at the end of the scope.
  // (EXT_RAM_BSS_ATTR static buffers were in internal RAM - see
  // Z2S_PsramBlock.) "name" stays a real array, so sizeof(name) still works.
  #define Z2S_LOCAL_BUF(type, name, s3_size, c6_size) \
    Z2S_PsramBlock<type[c6_size]> name##_block; \
    type (&name)[c6_size] = *name##_block.get()

  #define Z2S_LOCAL_STRUCT(type, name) \
    Z2S_PsramBlock<type> name##_block; \
    type &name = *name##_block.get()
#else
  #define Z2S_LOCAL_BUF(type, name, s3_size, c6_size) \
    type name[c6_size] = {}

  #define Z2S_LOCAL_STRUCT(type, name) \
    type name = {}
#endif

/*****************************************************************************/

static inline bool isWsClientConnected() {
	
	return (GUIstarted && ESPUI.WebSocket() && (ESPUI.WebSocket()->count() > 0));
}

/*****************************************************************************/

struct __attribute__((packed)) gui_command_msg_t {
	gui_commands gui_command;
	int32_t gui_command_value;
};

static QueueHandle_t gui_commands_queue = nullptr;

/*****************************************************************************/

bool addGUICommand(gui_commands gui_command, int32_t gui_command_value = 0) {

	if (gui_commands_queue == nullptr) {
		log_e("GUI commands queue not initialized!");
		return false;
	}

	const gui_command_msg_t msg = {
		.gui_command = gui_command,
		.gui_command_value = gui_command_value
	};

	if (xQueueSend(gui_commands_queue, &msg, 0) == pdTRUE) {
		return true;
	} else {
		log_e("GUI commands queue full!");
		return false;
	}
}

/*****************************************************************************/
/*****************************************************************************/

int32_t current_cluster_id = -1;
int32_t current_attribute_idx = -1;
int32_t current_Tuya_device_id = -1;
int32_t current_Tuya_datapoint_id = -1;

volatile uint8_t remove_all_devices_counter = 2;

volatile uint32_t ota_image_size = 0;
volatile uint32_t ota_image_last_offset = 0;
volatile uint32_t ota_image_last_update_ms = 0;
// last Zigbee OTA block served to a device, 0 = no transfer in progress
volatile uint32_t ota_image_activity_ms = 0;

static constexpr uint32_t ZIGBEE_OTA_IDLE_MS = 120000;
static constexpr const char Z2S_ZIGBEE_OTA_FILE[] =
  "/zigbee_ota/zigbee_ota_file.ota";

static bool Z2S_isZigbeeOtaTransferActive() {

	uint32_t activity_ms = ota_image_activity_ms;
	return (activity_ms != 0) && ((millis() - activity_ms) < ZIGBEE_OTA_IDLE_MS);
}

// Zigbee OTA file upload: per-request state kept in request->_tempObject
// (allocated with calloc, freed by the AsyncWebServerRequest destructor)
struct ZbOtaUploadState {
	bool        failed;
	int         code;
	const char *err;   // string literal
};

// an owner that sent nothing for this long may be taken over by a new upload
static constexpr uint32_t Z2S_OTA_UPLOAD_STALE_MS      = 30000;
static constexpr uint32_t Z2S_OTA_UPLOAD_FINISH_LOCK_MS = 3000;

// keeps the first failure - later ones are consequences of it
static void zbOtaUploadFail(ZbOtaUploadState *st, int code, const char *err) {

	if (st && !st->failed) {
		st->failed = true;
		st->code   = code;
		st->err    = err;
	}
}
//volatile uint32_t ota_image_last_offset = 0;

enum GuiBuildControlFlag : uint16_t {
	GUI_BUILD_CONTROL_FLAG_GATEWAY = 1 << 0,      // 0x0001
	GUI_BUILD_CONTROL_FLAG_CREDENTIALS = 1 << 1,  // 0x0002
	GUI_BUILD_CONTROL_FLAG_ZIGBEE = 1 << 2,       // 0x0004
	GUI_BUILD_CONTROL_FLAG_DEVICES = 1 << 3,      // 0x0008
	GUI_BUILD_CONTROL_FLAG_CHANNELS = 1 << 4,     // 0x0010
	GUI_BUILD_CONTROL_FLAG_ACTIONS = 1 << 5,      // 0x0020
	GUI_BUILD_CONTROL_FLAG_CA = 1 << 6,           // 0x0040
	GUI_BUILD_CONTROL_FLAG_AD = 1 << 7,           // 0x0080
	GUI_BUILD_CONTROL_FLAG_TCC = 1 << 8,          // 0x0100
	GUI_BUILD_CONTROL_FLAG_SB = 1 << 9,           // 0x0200
	GUI_BUILD_CONTROL_FLAG_PO = 1 << 10,          // 0x0400
	GUI_BUILD_CONTROL_FLAG_IR = 1 << 11,          // 0x0800
	GUI_BUILD_CONTROL_FLAG_LAST = 1 << 12         // 0x8000
};

volatile uint8_t controls_enabled_flags = 0xFF;

#define DEVICES_CONTROLS_ENABLED_FLAG 0x01
#define CLUSTERS_ATTRIBUTES_CONTROLS_ENABLED_FLAG 0x02
#define CHANNELS_CONTROLS_ENABLED_FLAG 0x04
#define TUYA_DEVICES_ENABLED_FLAG 0x08

volatile uint32_t advanced_device_present_flags = 0x00;

#define SONOFF_VALVE_PRESENT_FLAG 0x01
#define TUYA_GAS_DETECTOR_PRESENT_FLAG 0x02
#define MOES_ALARM_PRESENT_FLAG 0x04

bool isSonoffValvePresent = false;
bool isSonoffDualValvePresent = false;
bool isTuyaGasDetectorPresent = false;
bool isMoesAlarmPresent = false;

volatile uint16_t custom_cmd_tsn = 0;
volatile uint8_t Tuya_custom_cmd_dp = 0xFF;
volatile uint16_t current_Tuya_payload_label = 0;

// Tuya payload text: written by GUI_onTuyaCustomClusterReceive() on the
// Zigbee/Gemini task, shown by loopTask (gui_cmd_tuya_payload_received).
static constexpr uint16_t TUYA_PAYLOAD_HEX_MAX = 48;  // bytes shown as hex
static char s_tuya_payload_text[256] = {};
static portMUX_TYPE s_tuya_payload_mux = portMUX_INITIALIZER_UNLOCKED;

volatile int16_t current_action_counter = -1;
volatile int16_t new_action_id = -1;
volatile int16_t current_action_id = -1;

int32_t current_ir_device_id = -1;
volatile int16_t current_ir_code_counter = -1;
volatile int16_t current_ir_code_id = -1;
volatile int16_t new_ir_code_id = -1;
volatile bool ir_code_learning_gui_active = false;

volatile ActionGUIState current_action_gui_state = VIEW_ACTION;
volatile ActionGUIState previous_action_gui_state = VIEW_ACTION;
volatile IrCodeGUIState current_ir_gui_state = VIEW_IR_CODE;

volatile int16_t current_message_counter = -1;
volatile int16_t new_message_id = -1;
volatile int16_t current_message_id = -1;


volatile PushoverMessageGUIState current_pushover_message_gui_state =
  VIEW_PUSHOVER_MESSAGE;
volatile PushoverMessageGUIState previous_pushover_message_gui_state =
  VIEW_PUSHOVER_MESSAGE;


#define GUI_CB_ENABLE_GUI_FLAG 0x0100
#define GUI_CB_FORCE_CONFIG_FLAG 0x0101
#define GUI_CB_GUI_DELAY_FLAG 0x0102
#define GUI_CB_ACR_TIMEOUT_FLAG 0x0103
#define GUI_CB_SAVE_MDNS_NAME_FLAG 0x0104
#define GUI_CB_REBUILD_CHANNELS_FLAG 0x0105
#define GUI_CB_USE_NEW_AT_FLAG 0x0106
#define GUI_CB_GUI_RESTART_FLAG 0x0107
#define GUI_CB_SAVE_SOLAR_LOCATION_FLAG 0x010B
#define GUI_CB_SAVE_EXTRA_HOST_FLAG 0x010C
#define GUI_CB_ZIGBEE_NCP_MODE_FLAG 0x010D
#define GUI_CB_SAVE_STATUS_LED_FLAG 0x010E
#define GUI_CB_SAVE_NCP_PINS_FLAG   0x010F
#define GUI_CB_SAVE_C6_BOARD_FLAG   0x0110
#define GUI_CB_RESTORE_IDENTITY_FLAG 0x0111
#define GUI_CB_DIAG_START_FLAG       0x0112
#define GUI_CB_DIAG_RESTART_FLAG     0x0113
#define GUI_CB_DIAG_STOP_FLAG        0x0114
#define GUI_CB_DIAG_DELETE_FLAG      0x0115
#define GUI_CB_SAVE_PASSWORD_FLAG    0x0116
#define GUI_CB_REMOVE_PASSWORD_FLAG  0x0117
#define GUI_CB_TELNET_FLAG           0x0118
#define GUI_CB_CLEAR_RESTARTS_FLAG   0x0119

/*****************************************************************************/
// Host names the GUI accepts (request guard in Z2S_ESPUI.h). IP addresses,
// localhost and *.local always work; the network host name and the mDNS
// name are added here, plus one name the user may set for their own DNS
// name or reverse proxy ("*" = any name).

static constexpr char Z2S_GATEWAY_EXTRA_HOST[] PROGMEM = "Z2S_extra_host";

static char s_gui_extra_host[Z2S_HOST_NAME_MAX + 1] = {};
static bool s_gui_extra_host_loaded = false;

static void Z2S_loadGuiExtraHost() {

	if (s_gui_extra_host_loaded)
		return;
	s_gui_extra_host_loaded = true;

	auto cfg = Supla::Storage::ConfigInstance();
	if (!cfg || !cfg->getString(
			Z2S_GATEWAY_EXTRA_HOST, s_gui_extra_host, sizeof(s_gui_extra_host)))
		s_gui_extra_host[0] = '\0';
}

static void Z2S_applyGuiHostNames() {

	Z2S_loadGuiExtraHost();

	Z2S_HostNames names;
	snprintf(names.mdns, sizeof(names.mdns), "%s", GatewayMDNSLocalName);

	size_t net_count = 0;
	for (auto *net = Supla::Network::FirstInstance();
	     net != nullptr && net_count < Z2S_HOST_NET_NAMES;
	     net = Supla::Network::NextInstance(net)) {

		const char *hostname = net->getHostname();
		if (hostname && hostname[0])
			snprintf(names.net[net_count++], sizeof(names.net[0]), "%s", hostname);
	}
	snprintf(names.extra, sizeof(names.extra), "%s", s_gui_extra_host);

	ESPUI.setHostNames(names);
}

#define GUI_CB_SAVE_FLAG 0x1000
#define GUI_CB_RESTART_FLAG 0x1001

#define GUI_CB_PAIRING_FLAG 0x2001
#define GUI_CB_FORCE_LEAVE_FLAG 0x2002
#define GUI_CB_FACTORY_FLAG 0x2003
#define GUI_CB_GET_TX_FLAG 0x2004
#define GUI_CB_SET_TX_FLAG 0x2005
#define GUI_CB_GET_PC_FLAG 0x2006
#define GUI_CB_SET_PC_FLAG 0x2007
#define GUI_CB_SET_INSTALLATION_CODE_FLAG 0x2008
#define GUI_CB_CLEAR_INSTALLATION_CODES_FLAG 0x2009

#define GUI_CB_BATTERY_VOLTAGE_MIN_FLAG 0x3000
#define GUI_CB_BATTERY_VOLTAGE_MAX_FLAG 0x3001
#define GUI_CB_DISABLE_PERCENTAGE_MSG_FLAG 0x3002
#define GUI_CB_DISABLE_VOLTAGE_MSG_FLAG 0x3003

#define GUI_CB_UPDATE_DEVICE_NAME_FLAG 0x3005

#define GUI_CB_SWBUILD_FLAG 0x3010
#define GUI_CB_RSSI_FLAG 0x3011

#define GUI_CB_READ_ATTR_FLAG 0x3020
#define GUI_CB_WRITE_ATTR_FLAG 0x3021
#define GUI_CB_CONFIG_REPORT_FLAG 0x3022
#define GUI_CB_READ_CONFIG_FLAG 0x3023
#define GUI_CB_CUSTOM_CMD_FLAG 0x3024

#define GUI_CB_BIND_CLUSTER_FLAG 0x3028
#define GUI_CB_BIND_CLUSTER_2_FLAG 0x3029

#define GUI_CB_SINGLE_FLAG 0x3030
#define GUI_CB_WITH_CHANNELS_FLAG 0x3031
#define GUI_CB_ALL_FLAG 0x3032

#define GUI_CB_UPDATE_CHANNEL_NAME_FLAG 0x4000
#define GUI_CB_UPDATE_CHANNEL_DESC_FLAG 0x4001
#define GUI_CB_UPDATE_CHANNEL_SUB_ID_FLAG 0x4002
#define GUI_CB_UPDATE_CHANNEL_FUNC_FLAG 0x4003
#define GUI_CB_UPDATE_LOCAL_CHANNEL_FUNCTION_FLAG 0x4004
#define GUI_CB_DISABLE_CHANNEL_NOTIFICATIONS_FLAG 0x4005
#define GUI_CB_TRV_AUTO_TO_SCHEDULE_FLAG 0x4006
#define GUI_CB_SET_SORWNS_ON_START_FLAG 0x4007
#define GUI_CB_TRV_FIXED_CALIBRATION_FLAG 0x4008
#define GUI_CB_TRV_AUTO_TO_SCHEDULE_MANUAL_FLAG 0x4009
#define GUI_CB_TRV_COOPERATIVE_CHILDLOCK_FLAG 0x400A
#define GUI_CB_ENABLE_RESEND_TEMPERATURE_FLAG 0x400B
#define GUI_CB_SKIP_SUBDEVICE_REGISTRATION_FLAG 0x400C
#define GUI_CB_EM_SW_REVERSE_ENERGY_FLAG 0x400D
#define GUI_CB_RGBCCT_INVERT_CT_FLAG 0x400E
#define GUI_CB_RGBCCT_DIM_STOPS_AT_MIN_FLAG 0x400F

#define GUI_CB_UPDATE_KEEPALIVE_FLAG 0x4020
#define GUI_CB_UPDATE_TIMEOUT_FLAG 0x4021
#define GUI_CB_UPDATE_REFRESH_FLAG 0x4022

#define GUI_CB_UPDATE_PARAM_1_FLAG 0x4030
#define GUI_CB_UPDATE_PARAM_2_FLAG 0x4031
#define GUI_CB_UPDATE_PARAM_3_FLAG 0x4032
#define GUI_CB_UPDATE_PARAM_4_FLAG 0x4033

#define GUI_CB_SAVE_PROGRAM_FLAG 0x5000
#define GUI_CB_LOAD_PROGRAM_FLAG 0x5001
#define GUI_CB_START_PROGRAM_FLAG 0x5002
#define GUI_CB_STOP_PROGRAM_FLAG 0x5003
#define GUI_CB_SEND_PROGRAM_FLAG 0x5004
#define GUI_CB_SEND_PROGRAM_2_FLAG 0x5005

#define GUI_CB_SELF_TEST_FLAG 0x6000
#define GUI_CB_SILENCE_FLAG 0x6001
#define GUI_CB_SEND_RINGTONE_FLAG 0x6002
#define GUI_CB_SEND_TIME_FLAG 0x6003

#define GUI_CB_SEND_VOLUME_FLAG 0x7000
#define GUI_CB_SEND_MELODY_FLAG 0x7001
#define GUI_CB_SEND_DURATION_FLAG 0x7002

#define GUI_CB_SEND_TUYA_REQUEST_FLAG 0x8000
#define GUI_CB_SEND_TUYA_QUERY_FLAG 0x8001

#define GUI_CB_ACTION_FIRST_FLAG 0x9000
#define GUI_CB_ACTION_NEXT_FLAG 0x9001
#define GUI_CB_ACTION_PREV_FLAG 0x9002
#define GUI_CB_ACTION_LAST_FLAG 0x9003

#define GUI_CB_ACTION_EDIT_FLAG 0x9010
#define GUI_CB_ACTION_NEW_FLAG 0x9011
#define GUI_CB_ACTION_SAVE_FLAG 0x9012
#define GUI_CB_ACTION_CANCEL_FLAG 0x9013
#define GUI_CB_ACTION_REMOVE_FLAG 0x9014
#define GUI_CB_ACTION_COPY_FLAG 0x9015
#define GUI_CB_ACTION_CHAIN_FLAG 0x9016

#define GUI_CB_ADD_SB_1X_FLAG 0xA000
#define GUI_CB_ADD_SB_2X_FLAG 0xA001

#define GUI_CB_PUSHOVER_SAVE_DATA_FLAG 0xB000
#define GUI_CB_PUSHOVER_MESSAGE_FIRST_FLAG 0xB001
#define GUI_CB_PUSHOVER_MESSAGE_NEXT_FLAG 0xB002
#define GUI_CB_PUSHOVER_MESSAGE_PREV_FLAG 0xB003
#define GUI_CB_PUSHOVER_MESSAGE_LAST_FLAG 0xB004

#define GUI_CB_PUSHOVER_MESSAGE_EDIT_FLAG 0xB010
#define GUI_CB_PUSHOVER_MESSAGE_NEW_FLAG 0xB011
#define GUI_CB_PUSHOVER_MESSAGE_SAVE_FLAG 0xB012
#define GUI_CB_PUSHOVER_MESSAGE_CANCEL_FLAG 0xB013
#define GUI_CB_PUSHOVER_MESSAGE_REMOVE_FLAG 0xB014
#define GUI_CB_PUSHOVER_MESSAGE_COPY_FLAG 0xB015

#define GUI_CB_IR_CODE_NEW_FLAG    0xC001
#define GUI_CB_IR_CODE_EDIT_FLAG   0xC002
#define GUI_CB_IR_CODE_COPY_FLAG   0xC003
#define GUI_CB_IR_CODE_SAVE_FLAG   0xC004
#define GUI_CB_IR_CODE_CANCEL_FLAG 0xC005
#define GUI_CB_IR_CODE_REMOVE_FLAG 0xC006
#define GUI_CB_IR_CODE_LEARN_FLAG  0xC007
#define GUI_CB_IR_CODE_SEND_FLAG   0xC008


static constexpr char *three_dots_str PROGMEM = "...";
static constexpr char *empty_str PROGMEM = "";

static constexpr char *device_query_failed_str PROGMEM =
  "Device data query failed - try to wake it up first!";

static constexpr char *device_async_query_str PROGMEM =
  "Device data query sent asynchronously";

constexpr const char device_query_attr_size_error_str[] PROGMEM =
  PAYLOAD_ERROR_MSG("Error - attribute size has to be in range 0...",
                    MAX_ZIGBEE_PAYLOAD_SIZE);

static constexpr char *Tuya_device_payload_size_error_str PROGMEM =
  "Error - Tuya DP payload size has to be in range 0..58";

static constexpr char *device_query_attr_size_mismatch_str PROGMEM =
  "Error - payload size and value length mismatch "
  "(2 hex digits per byte, or a number for 1..4 byte types)";

static constexpr char *Tuya_device_payload_size_mismatch_str PROGMEM =
  "Error - Tuya payload type length and payload value length mismatch";

static constexpr char *factory_reset_enabled_str PROGMEM =
  "ZigBee stack factory reset enabled";

static constexpr char *factory_reset_disabled_str PROGMEM =
  "ZigBee stack factory reset disabled";

/*static constexpr char *zigbee_tx_power_text_str PROGMEM =
  "Press Read to get current value or enter value between "
  "-24 and 20 and press Update";*/

/*static constexpr char *zigbee_primary_channel_info_str PROGMEM =
  "Press Read to get current value or enter value between "
  "11 and 26 and press Update";*/

static constexpr char *zigbee_channel_confirm_str PROGMEM =
  "Move the Zigbee network from channel %u to channel %u?<br>"
  "Press <b><i>Change</i></b> again within 30 s to confirm.<br><br>"
  "Mains-powered devices (routers) follow at once. "
  "Battery devices find the network again after their next "
  "failed poll - some only after a button press, a few older "
  "ones may need re-pairing.<br>"
  "TIP: <b>don't remove</b> such a device from the gateway before "
  "re-pairing - its channels and actions will remain unchanged.";

static constexpr char *zigbee_channel_started_str PROGMEM =
  "Channel change to %u started. "
  "Press <b><i>Read</i></b> in about 25 s to check the result.";

static constexpr char *zigbee_channel_saved_str PROGMEM =
  "Channel %u saved - Zigbee is not running, the network will be "
  "formed on this channel after a Zigbee factory reset.";

static constexpr char *OTA_server_notify_success_str PROGMEM =
  "OTA upgrade server notify sent successfully!";

static constexpr char *OTA_server_notify_failure_str PROGMEM =
  "OTA upgrade server notify failed!";

static constexpr char *dest_thermometer_address_desc =
  "Enter destination thermometer IP address or mDNS name. For mDNS use <b><i>"
	"mdns://</i></b> prefix, e.g. mdns://my_gateway or enter 0.0.0.0 for local "
	"temperature forwarding";

static constexpr char *dest_thermometer_channel_desc =
  "Enter destination thermometer channel #";
static constexpr char *src_thermometer_channel_desc =
  "Enter source local channel #";
static constexpr char *src_thermometer_or_hvac_channel_desc =
  "Enter source local thermometer or HVAC channel #";
static constexpr char *dst_local_pwm_channel_desc =
  "Enter destination LocalPWM or Relay channel # (or -1 to disable)";

static constexpr char *keepalive_desc =
  "keepalive (s) \u2022 turn on delay (s) \u2022 hold repeat (ms) "
  "\u2022 TPI period (s) [CalcGPM]";

static constexpr char *timeout_desc =
  "timeout (s) \u2022 turn off delay (s) [logical gates] "
  "\u2022 TPI min on/off (s) [CalcGPM]";

static constexpr char *refresh_desc =
  "refresh(s) [ElectricityMeter] \u2022 autoset(s) [VirtualBinary] \u2022 "
  "repeat(s) [HttpBinary] \u2022 debounce(ms) [VirtualSceneSwitch] \u2022 "
  "thermometers timeout(s) [Remote Thermometer] \u2022 "
  "read interval(s) [VirtualThermhygrometer] \u2022 "
  "send gap(ms) [Tuya LED controller, 0 = 350]";

static constexpr char *disabledstyle PROGMEM =
  "background-color: #bbb; border-bottom: #999 3px solid;";

static constexpr char *clearLabelStyle PROGMEM =
  "background-color: unset; width: 100%;";

// Settings rows (Gateway tab). The page moves width and margin to the
// wrapper of a field, so each row adds up to 100 % on any screen.
static constexpr char *settingsEmptyLabelStyle PROGMEM = "display: none;";

static constexpr char *settingsFieldStyle PROGMEM =
  "width: calc(100% - 105px); margin: 6px 5px 0 5px;";

static constexpr char *settingsHalfFieldStyle PROGMEM =
  "width: calc(50% - 58px); min-width: 150px; margin: 6px 5px 0 5px;";

// Two in a row, the buttons below them
static constexpr char *settingsPairFieldStyle PROGMEM =
  "width: calc(50% - 20px); min-width: 150px; margin: 6px 5px 0 5px;";

static constexpr char *settingsWideFieldStyle PROGMEM =
  "width: calc(100% - 10px); margin: 6px 5px 0 5px;";

static constexpr char *settingsButtonStyle PROGMEM =
  "width: 85px; margin: 6px 5px 0 5px;";

static constexpr char *settingsWideButtonStyle PROGMEM =
  "width: 220px; margin: 6px 5px 10px 5px;";

static constexpr char *settingsSwitcherStyle PROGMEM =
  "width: calc(100% - 10px); margin: 10px 5px 0 5px;";

static constexpr char *settingsHintStyle PROGMEM =
  "display: block; width: calc(100% - 10px); margin: 2px 5px 10px 5px; "
  "padding: 0; background-color: unset; text-align: left; font-size: 85%; "
  "font-style: normal; font-weight: normal;";

// Under a switcher, which is centred
static constexpr char *settingsSwitcherHintStyle PROGMEM =
  "display: block; width: calc(100% - 10px); margin: 2px 5px 10px 5px; "
  "padding: 0; background-color: unset; text-align: center; font-size: 85%; "
  "font-style: normal; font-weight: normal;";

static constexpr char *clearFlagsLabelStyle PROGMEM =
  "background-color: unset; width: 50%; "
  "vertical-align: text-top;"
  //"margin-left: .3rem; margin-right: .3rem; "
  "font-size: 85%; font-style: normal; "
  "font-weight: normal;";

//

#include <Arduino.h>


//static const char *myCustomJS = R"=====(

//)=====";

static const char *working_str = "";

bool isNumber(String &str);

const char *getSuplaChannelTypeName(int32_t channelType);
const char *getSuplaChannelFuncName(int32_t channelType, int32_t channelFunc);
const char *getZ2SDeviceDescName(uint32_t modelID);
const char *getZigbeeDataTypeName(uint8_t dataType);

uint16_t Z2S_getGUIBuildControlFlags(gui_modes_t mode);

void buildGatewayTabGUI();
void buildCredentialsGUI();
void buildZigbeeTabGUI();
void buildDevicesTabGUI();
void buildChannelsTabGUI();
void buildAdvancedDevicesTabGUI();
void buildTuyaCustomClusterTabGUI();
void buildPushoverTabGUI();

void updateChannelInfoLabel(
	int16_t channel_slot = -2, bool sort_local_function_selector = true);
void updateDeviceInfoLabel(uint8_t device_slot);

void gatewayCallback(BasicControl *sender, int type, void *param);
void selectGuiModeCallback(BasicControl *sender, int type, void *param);
void switchGUIBuildFlagCallback(BasicControl *sender, int type, void *param);
#if Z2S_ENABLE_LUA
void switchLuaEnabledCallback(BasicControl *sender, int type, void *param);
void switchSuplanCallback(BasicControl *sender, int type, void *param);
#endif
void enterWifiDetailsCallback(BasicControl *sender, int type, void *param);
void textCallback(BasicControl *sender, int type, void *param);
void generalCallback(BasicControl *sender, int type, void *param);
void onZigbeeTabCallback(BasicControl *sender, int type, void *param);
void onChannelsTabCallback(BasicControl *sender, int type, void *param);
void generalMinMaxCallback(BasicControl *sender, int type, void *param);
void endpointCallback(BasicControl *sender, int type, void *param);
void switchCallback(BasicControl *sender, int type, void *param);
void deviceSelectorCallback(BasicControl *sender, int type, void *param);
void clustersattributesdeviceSelectorCallback(BasicControl *sender, int type, void *param);
void advancedDeviceSelectorCallback(BasicControl *sender, int type, void *param);
void TuyaDeviceSelectorCallback(BasicControl *sender, int type, void *param);
void TuyaDatapointIdSelectorCallback(BasicControl *sender, int type, void *param);
void TuyaDatapointTypeSelectorCallback(BasicControl *sender, int type, void *param);
void enableDeviceControls(bool enable);
void enableClustersAttributesControls(bool enable);
void removeDeviceCallback(BasicControl *sender, int type, void *param);
void startDeviceOTACallback(BasicControl *sender, int type, void *param);
void channelSelectorCallback(BasicControl *sender, int type, void *param);
void enableChannelControls(bool enable);
void enableLAHPanel(bool enable);
void enableTuyaDevicesControls(bool enable);
void editDeviceCallback(BasicControl *sender, int type, void *param);
void editChannelCallback(BasicControl *sender, int type, void *param);
void editChannelFlagsCallback(BasicControl *sender, int type, void *param);
void batteryCallback(BasicControl *sender, int type, void *param);
void batterySwitcherCallback(BasicControl *sender, int type, void *param);
void removeChannelCallback(BasicControl *sender, int type, void *param);
void removeChannelCallbackCmd();
void getClustersAttributesQueryCallback(BasicControl *sender, int type, void *param);
void getZigbeeDeviceQueryCallback(BasicControl *sender, int type, void *param);
void pairingSwitcherCallback(BasicControl *sender, int type, void *param);
void generalZigbeeCallback(BasicControl *sender, int type, void *param);
void datatypeCallback(BasicControl *sender, int type, void *param);
void clusterCallback(BasicControl *sender, int type, void *param);
void attributeCallback(BasicControl *sender, int type, void *param);
void valueCallback(BasicControl *sender, int type, void *param);
void valveCallback(BasicControl *sender, int type, void *param);
void TuyaCustomCmdCallback(BasicControl *sender, int type, void *param);
void actionsTableCallback(BasicControl *sender, int type, void *param);
void actionsTableCallbackCmd(uint32_t gui_cb_action_flag);
void actionSelectorCallback(BasicControl *sender, int type, void *param);
void addLocalActionHandlerCallback(
  BasicControl *sender, int type, void *param);
void addLocalChannelCallback(
  BasicControl *sender, int type, void *param);
void scanOneWireCallback(BasicControl *sender, int type, void *param);
static void scanOneWireMain(int32_t pin);
void addSwitchbotCallback(BasicControl *sender, int type, void *param);
void saveSwitchbotCallback(BasicControl *sender, int type, void *param);
void pushoverMessagesCallback(BasicControl *sender, int type, void *param);
void pushoverMessagesCallbackMain(int32_t flag);
void hiddenNumberCallback(BasicControl *sender, int type, void *param);
void removeDeviceCallbackCmd(int32_t remove_flag);
void editDeviceMain(uint32_t update_device_flag);
void valveCallbackMain(int32_t flag_id);

void enableControlStyle(uint16_t control_id, bool enable);

void clusterCallbackCmd();
void TuyaDeviceSelectorCmd(int32_t device_slot);
void TuyaCustomCmdMain(int32_t custom_flag);
void getClustersAttributesQueryMain(int32_t custom_flag);
void getZigbeeDeviceQueryMain(int32_t query_flag);
void startDeviceOTAMain();

void editChannelMain(uint32_t update_channel_flag);

void rebuildTuyaDevicesDatapointsList(uint8_t Tuya_device_slot);

void fillGatewayGeneralnformation(char *buf, uint16_t buf_max_len = 768);
void fillMemoryUptimeInformation(char *buf, uint16_t buf_max_len = GATEWAY_STATUS_SIZE);

void updateActionSummary(z2s_channel_action_t &new_action);

void irDeviceSelectorCallback(BasicControl *sender, int type, void *param);
void irCodesTableCallback(BasicControl *sender, int type, void *param);
void irDeviceSelectorCmd(int32_t device_slot);

static bool appendEscapedJsonString(
  char *buf, size_t bufSize, size_t &offset, const char *str);

void buildPushoverMessagesTableJsonPayload(
  uint16_t ui_label_id, int target_message_index);
void enablePushoverTable(bool enable);
void updatePushoverMessageButtons();
void sendPushoverMessageRowEdit(uint16_t ui_label_id, int target_row_index);


/*****************************************************************************/

bool new_connect = false;

// GUI window limit (asked by Z2S_ESPUI on each new websocket connection,
// in the async_tcp task). Every open window costs the gateway its own TCP
// buffers and update queue; on C6 (no PSRAM) that heap is short, more so
// while the Lua VM holds its arena.
uint8_t guiMaxWsClients() {
#if defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM)
	return 5;
#else
#if Z2S_ENABLE_LUA
	if (Z2S_LuaEngine::instance().arenaHeld()) return 1;
#endif
	return 2;
#endif
}

void onWsConnectCallback() {

	log_i("onWsConnectCallback");

	/*if (ESPUI.WebSocket()) {
		
		ESPUI.WebSocket()->cleanupClients(2);
	}*/

	new_connect = true;
}

/*****************************************************************************/

static uint32_t last_sync_all_ms = 0;

void onWsCustomCmdCallback(uint16_t ws_custom_cmd) {

	log_i("onWsCustomCmdCallback %u", ws_custom_cmd);

	switch (ws_custom_cmd) {
		case 1:
			addGUICommand(gui_cmd_sort_zbdevices_selectors, -1);
			addGUICommand(gui_cmd_sort_channels_selectors, -1);
			addGUICommand(gui_cmd_synchronize_all);
			addGUICommand(gui_cmd_build_actions_table, 0);
			addGUICommand(gui_cmd_build_ir_codes_table, 0);
			addGUICommand(gui_cmd_build_pushover_messages_table, 0);
			break;
	}
}

/*****************************************************************************/

// POST /restart while the loop is responsive: same soft restart as the
// "Restart" button. Called by ESPUI.loop() on loopTask.
void onRestartRequestCallback() {

	log_i("onRestartRequestCallback - soft restart");
	SuplaDevice.scheduleSoftRestart(1000);
}

/*****************************************************************************/

static void sendWsTextAllThrottled(const char *payload, size_t len) {
	
	ESPUI.wsTextAll(payload, len, true);
}

/*****************************************************************************/

static const char *json_payload_fmt =
  "{\"type\":\"EXEC_JS\",\"code\":\" %s \"}";

	
void sendJSToWebsocket(char *jsCode) {

	char json_payload[256];

	snprintf(json_payload, sizeof(json_payload), json_payload_fmt, jsCode);

	sendWsTextAllThrottled(json_payload, strlen(json_payload));
}

/*****************************************************************************/

size_t parseCsvNumbers(const char *input, long *outArray, size_t maxElements) {

	if (!input || !outArray || maxElements == 0)
		return 0;

	size_t count = 0;
	char *endPtr = nullptr;
	const char *current = input;

	while (*current != '\0' && count < maxElements) {

		long val = strtol(current, &endPtr, 10);

		if (current == endPtr)
			break;

		outArray[count++] = val;
		current = endPtr;

		if (*current == ',')
			current++;
	}
	return count;
}

/*****************************************************************************/

size_t parseCsvFloats(const char *input, float *outArray, size_t maxElements) {

	if (!input || !outArray || maxElements == 0)
		return 0;

	size_t count = 0;
	char *endPtr = nullptr;
	const char *current = input;

	while (*current != '\0' && count < maxElements) {

		float val = strtof(current, &endPtr);
		if (current == endPtr)
			break;

		outArray[count++] = val;
		current = endPtr;

		while (*current == ' ' || *current == '\t')
			current++;
		if (*current == ',')
			current++;
	}
	return count;
}

/*****************************************************************************/

bool bytesToHex(const uint8_t src[8], char *dst, size_t dstSize) {

	if (!src || !dst || dstSize < 17)
		return false;

	snprintf(
	  dst, dstSize, "%02X%02X%02X%02X%02X%02X%02X%02X", src[0], src[1], src[2],
	  src[3], src[4], src[5], src[6], src[7]);

	return true;
}

/*****************************************************************************/

static inline int hexCharToNibble(char c) {

	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return -1;  // Invalid hex character
}

/*****************************************************************************/

bool hexToBytes(const char *src, uint8_t dst[8]) {

	if (!src || !dst)
		return false;

	for (size_t i = 0; i < 8; ++i) {

		int high = hexCharToNibble(src[i * 2]);
		int low = hexCharToNibble(src[i * 2 + 1]);

		if (high < 0 || low < 0)
			return false;

		dst[i] = static_cast<uint8_t>((high << 4) | low);
	}
	return true;
}

/*****************************************************************************/

uint16_t addEmptyLineLabel(uint16_t parent_id) {

	uint16_t label_id = ESPUI.addControl(
	  Control::Type::Label, empty_str, empty_str, Control::Color::None,
	  parent_id);
	ESPUI.setElementStyle(label_id, clearLabelStyle);
	return label_id;
}

void addFlagsLabel(const char *label, uint16_t parent_id) {

	ESPUI.setElementStyle(
	  ESPUI.addControl(
	    Control::Type::Label, empty_str, label, Control::Color::None,
	    parent_id),
	  clearFlagsLabelStyle);
}

uint16_t addClearLabel(const char *label, uint16_t parent_id) {

	auto label_id = ESPUI.addControl(
	  Control::Type::Label, empty_str, label, Control::Color::None,
	  parent_id);
	ESPUI.setElementStyle(label_id, clearLabelStyle);
	return label_id;
}

/*****************************************************************************/

bool isNumber(String &str) {

	unsigned int stringLength = str.length();

	if (stringLength == 0) {
		return false;
	}

	//boolean seenDecimal = false;

	for (unsigned int i = 0; i < stringLength; ++i) {
		if (isDigit(str.charAt(i))) {
			continue;
		}

		/*if (str.charAt(i) == '.') {
            if (seenDecimal) {
                return false;
            }
            seenDecimal = true;
            continue;
        }*/
		return false;
	}
	return true;
}

/*****************************************************************************/

static const char local_channel_text[] = "Local channel";

const char *getSuplaChannelTypeName(int32_t channelType) {

	switch (channelType) {

		case SUPLA_CHANNELTYPE_BINARYSENSOR:
			return "Binary sensor";
		case SUPLA_CHANNELTYPE_RELAY:
			return "Relay";
		case SUPLA_CHANNELTYPE_THERMOMETER:
			return "Thermometer";
		case SUPLA_CHANNELTYPE_HUMIDITYSENSOR:
			return "Humidity sensor";
		case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR:
			return "Humidity and temperature sensor";
		case SUPLA_CHANNELTYPE_PRESSURESENSOR:
			return "Pressure sensor";
		case SUPLA_CHANNELTYPE_DIMMER:
			return "Dimmer";
		case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
			return "RGB controller";
		case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
			return "Dimmer and RGB controller";
		case SUPLA_CHANNELTYPE_ELECTRICITY_METER:
			return "Electricity meter";
		case SUPLA_CHANNELTYPE_THERMOSTAT:
			return "Thermostat";
		case SUPLA_CHANNELTYPE_HVAC:
			return "HVAC";
		case SUPLA_CHANNELTYPE_VALVE_OPENCLOSE:
			return "Valve open/close";
		case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
			return "General Purpose Measurement";
		case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER:
			return "General Purpose Meter";
		case SUPLA_CHANNELTYPE_ACTIONTRIGGER:
			return "Action Trigger";
		case SUPLA_CHANNELTYPE_LOCALCHANNEL:
			return local_channel_text;
		case -1:
			return "Undefined Supla channel type";
		default:
			return "Unknown Supla channel type";
	}
}

/*****************************************************************************/

const char *getSuplaChannelFuncName(int32_t channelType, int32_t channelFunc) {

	switch (channelType) {

		case SUPLA_CHANNELTYPE_BINARYSENSOR:
			return Supla::getBinarySensorChannelName(channelFunc);
		case SUPLA_CHANNELTYPE_RELAY:
			return Supla::getRelayChannelName(channelFunc);
		default:
			return getSuplaChannelTypeName(channelType);
	}
	//currently unused
	/*switch (channelFunc) {

		case SUPLA_CHANNELFNC_THERMOMETER:
			return "Temperature measurement";
		case SUPLA_CHANNELFNC_HUMIDITY:
			return "Humidity measurement";
		case SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE:
			return "Humidity and temperature measurement";
		case SUPLA_CHANNELFNC_DIMMER:
			return "Dimmer control";
		case SUPLA_CHANNELFNC_RGBLIGHTING:
			return "RGB control";
		case SUPLA_CHANNELFNC_ELECTRICITY_METER:
			return "Electricity measurement";
		case SUPLA_CHANNELFNC_HVAC_THERMOSTAT:
			return "HVAC/Thermostat control";
		case SUPLA_CHANNELFNC_VALVE_OPENCLOSE:
			return "Valve open/close control";
		case SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT:
			return "General puropose measurement";
		case SUPLA_CHANNELFNC_ACTIONTRIGGER:
			return "Action trigger control";
		default:
			return "Unknown Supla channel function";
	}*/
}

/*****************************************************************************/

const char *getZ2SDeviceDescName(uint32_t modelID) {

	switch (modelID) {

		case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR:
		case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_1:
		case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_SENSOR:
			return "Temperature and humidity sensor(0x402, 0x405)";

		case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL:
		case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT:
			return "Temperature and humidity sensor(0x20, 0x402, 0x405)";

		case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR:
			return "Temperature and humidity sensor(Tuya 0xEF00)";

		case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_HUMIX10:
			return "Temperature and humidity(x10) sensor(0x402, 0x405)";

		case Z2S_DEVICE_DESC_TEMPHUMIPRESSURE_SENSOR:
		case Z2S_DEVICE_DESC_LUMI_TEMPHUMIPRESSURE_SENSOR:
		case Z2S_DEVICE_DESC_LUMI_TEMPHUMIPRESSURE_SENSOR_2:
		case Z2S_DEVICE_DESC_SONOFF_TEMPHUMIPRESSURE_SENSOR:
			return "Temperature, pressure and humidity sensor(0x402, 0x403, 0x405)";

		case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR:
			return "Tuya soil temperature(/10) and humidity sensor(0xEF00)";

		case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR_1:
			return "Tuya soil temperature(/1) and humidity sensor(0xEF00)";

		case Z2S_DEVICE_DESC_TUYA_ILLUMINANCE_SENSOR:
			return "Tuya illuminance sensor (0x400)";

		case Z2S_DEVICE_DESC_TUYA_ILLUZONE_SENSOR:
			return "Illuminance and IAS Zone sensor (0x400, 0x500)";

		case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR:
			return "Tuya rain and illuminance sensor (0xEF00)";

		case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR:
			return "IAS Zone sensor: ALARM1(0x500)";

		case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_2_T:
			return "IAS Zone sensor: ALARM1, ALARM2, TAMPER(0x500)";

		case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_T_B:
			return "IAS Zone sensor: ALARM1, TAMPER, LOW BATTERY(0x500)";

		case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_B:
		case Z2S_DEVICE_DESC_TUYA_IAS_ZONE_1_B_SENSOR:
			return "IAS Zone sensor: ALARM1, LOW BATTERY(0x500)";

		case Z2S_DEVICE_DESC_IKEA_IAS_ZONE_SENSOR:
			return "IKEA IAS Zone sensor(0x6, 0x500)";

		case Z2S_DEVICE_DESC_IKEA_VALLHORN_1:
			return "IKEA VALLHORN Wireless Motion Sensor(0x6, 0x406)";

		case Z2S_DEVICE_DESC_LUMI_MAGNET_SENSOR:
			return "LUMI magnet sensor(0x6)";

		case Z2S_DEVICE_DESC_LUMI_MOTION_SENSOR:
			return "LUMI motion sensor(0x400, 0x406)";

		case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_SONOFF_T_B:
			return "Sonoff IAS Zone sensor: ALARM1, TAMPER, LOW BATTERY(0x500, 0xFC11)";

		case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR:
			return "Tuya vibration sensor(0xEF00)";

		case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR:
			return "Tuya smoke sensor: BATTERY LEVEL(0xEF00)";

		case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_1:
			return "Tuya vibration sensor: BATTERY STATE(0xEF00)";

		case Z2S_DEVICE_DESC_TUYA_CO_DETECTOR:
			return "Tuya CO sensor(0xEF00)";

		case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR:
			return "Tuya presence and motion state sensor (0xEF00)";

		case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5:
			return "Tuya presence sensor (0xEF00)";

		case Z2S_DEVICE_DESC_ADEO_SMART_PIRTH_SENSOR:
			return "ADEO smart PIRTH sensor";

		case Z2S_DEVICE_DESC_ADEO_CONTACT_VIBRATION_SENSOR:
			return "ADEO contact and vibration sensor";

		case Z2S_DEVICE_DESC_SONOFF_PIR_SENSOR:
			return "Sonoff PIR sensor";

		default:
			return "Unknown Zigbee model";
	}
}

/*****************************************************************************/

const char *getZigbeeDataTypeName(uint8_t dataType) {

	uint32_t zigbee_datatypes_count = sizeof(zigbee_datatypes) / 
		sizeof(zigbee_datatype_t);

	for (uint8_t datatypes_counter = 0; 
			 datatypes_counter < zigbee_datatypes_count; datatypes_counter++) {

		if (zigbee_datatypes[datatypes_counter].zigbee_datatype_id == dataType)
			return zigbee_datatypes[datatypes_counter].zigbee_datatype_name;
	}
	return "Unknown data type";
}

/*****************************************************************************/

static uint8_t gateway_info_channel = 0;  // channel shown in "General information"

void fillGatewayGeneralnformation(char *buf, uint16_t buf_max_len) {

	if (buf) {

		char Supla_GUID_str[128] = {};
		char extended_pan_id_str[24] = {};
		esp_zb_ieee_addr_t extended_pan_id;

		generateHexString(
		  Supla::RegisterDevice::getGUID(), Supla_GUID_str, SUPLA_GUID_SIZE);

		esp_zb_get_extended_pan_id(extended_pan_id);
		ieee_addr_to_str(extended_pan_id_str, extended_pan_id);

		gateway_info_channel = esp_zb_get_current_channel();

		// Zigbee network lines - left out when the gateway runs without the NCP
		char zigbee_info_buf[160] = {};

#if defined(USE_GEMINI_PROTOCOL_HOST)
		// NCP version, plus the C6's link pins when it isn't on its USB pins
		char ncp_version_buf[64];

		if (_zigbee_ncp_disabled)
			snprintf(ncp_version_buf, sizeof(ncp_version_buf),
			         "none - running without Zigbee");
		else
		if ((GeminiBridge::getNcpLinkPinTx() != GEMINI_NCP_DEFAULT_PIN_TX) ||
		    (GeminiBridge::getNcpLinkPinRx() != GEMINI_NCP_DEFAULT_PIN_RX))
			snprintf(ncp_version_buf, sizeof(ncp_version_buf),
			         "%s (C6 link TX%d/RX%d)", GeminiBridge::getNcpVersion(),
			         GeminiBridge::getNcpLinkPinTx(),
			         GeminiBridge::getNcpLinkPinRx());
		else
			snprintf(ncp_version_buf, sizeof(ncp_version_buf), "%s",
			         GeminiBridge::getNcpVersion());
#endif

#if defined(USE_GEMINI_PROTOCOL_HOST)
		if (!_zigbee_ncp_disabled)
#endif
		snprintf(
		  zigbee_info_buf, sizeof(zigbee_info_buf),
		  "<b><i>Network extended PAN ID:</i></b> <i>%s</i><br>"
		  "<b><i>Network current channel:</i></b> <i>%u</i><br><br>",
		  extended_pan_id_str, gateway_info_channel);

		snprintf_P(
		  buf, buf_max_len,
		  "<b><i>Flash chip real size:</b></i> %u B <b>| <i>Free Sketch Space:"
		  "</b></i> %u B <b>| <i>HeapSize:</b></i> %u B<br>"
		  "<br><b><i>Supla Device SDK version:</i></b> <i>%s</i><br>"
		  "<b><i>Supla GUID:</i></b> <i>%s</i><br>%s<br>"
		  "<b><i>Z2S Gateway version:</i></b> <i>%s</i><br><br>"
#if defined(USE_GEMINI_PROTOCOL_HOST)
			"<b><i>NCP module version:</i></b> <i>%s</i><br><br>"
#endif
		  "%s",
		  ESP.getFlashChipSize(), ESP.getFreeSketchSpace(), ESP.getHeapSize(),
		  suplaDeviceVersion, Supla_GUID_str, Z2S_configGuardHtml(), Z2S_VERSION, 
#if defined(USE_GEMINI_PROTOCOL_HOST)
			ncp_version_buf,
#endif			
			zigbee_info_buf);

		log_i("Device information %s", buf);
	}
}

/*****************************************************************************/

void fillMemoryUptimeInformation(char *buf, uint16_t buf_max_len) {

	if (buf) {

		time_t local_time_info;
		time(&local_time_info);

		struct tm tm_local = {};
		localtime_r(&local_time_info, &tm_local);

		char current_time_buffer[25];

		strftime(
		  current_time_buffer, sizeof(current_time_buffer), "%H:%M [%d.%m.%Y]",
		  &tm_local);

		char solar_info_buffer[128] = {};
		if (Supla::Clock::IsReady() &&
		    local_time_info >= Z2S_SOLAR_MIN_VALID_TIME) {
			Z2S_SunTimes sun = {};
			if (Z2S_Solar::getToday(tm_local, sun)) {
				if (sun.has_rise_set) {
					snprintf(
					  solar_info_buffer, sizeof(solar_info_buffer),
					  " <b>| <i>Sunrise:</i></b> %02u:%02u "
					  "<b>| <i>Sunset:</i></b> %02u:%02u",
					  static_cast<unsigned>(sun.rise_min / 60),
					  static_cast<unsigned>(sun.rise_min % 60),
					  static_cast<unsigned>(sun.set_min / 60),
					  static_cast<unsigned>(sun.set_min % 60));
				} else {
					snprintf(
					  solar_info_buffer, sizeof(solar_info_buffer),
					  " <b>| <i>Solar:</i></b> %s",
					  sun.polar_day ? "Polar day" : "Polar night");
				}
			}
		}

		uint32_t Supla_uptime_s = SuplaDevice.uptime.getUptime();

		uint32_t Supla_uptime_d = Supla_uptime_s / 86400;
		uint32_t Supla_uptime_h = (Supla_uptime_s % 86400) / 3600;
		uint32_t Supla_uptime_m = (Supla_uptime_s % 3600) / 60;
		uint32_t Supla_uptime_ss = Supla_uptime_s % 60;

		// C6 NCP lines - left out when the gateway runs without the NCP
		char ncp_status_buf[320] = {};

#if defined(USE_GEMINI_PROTOCOL_HOST)
		if (!_zigbee_ncp_disabled) {

		uint32_t c6_uptime_s  = GeminiBridge::getC6Millis() / 1000;
		uint32_t c6_uptime_d  = c6_uptime_s / 86400;
		uint32_t c6_uptime_h  = (c6_uptime_s % 86400) / 3600;
		uint32_t c6_uptime_m  = (c6_uptime_s % 3600) / 60;
		uint32_t c6_uptime_ss = c6_uptime_s % 60;

		char ncp_proto_buf[96] = {};
		if (!Zigbee.started()) {
			snprintf(
			  ncp_proto_buf, sizeof(ncp_proto_buf),
			  "<span style='color:#f87171'><b>OFFLINE</b></span>");
		} else if (GeminiBridge::isProtocolVersionMatch()) {
			snprintf(
			  ncp_proto_buf, sizeof(ncp_proto_buf),
			  "v%u (OK)", (unsigned)GeminiBridge::getNcpProtocolVersion());
		} else {
			snprintf(
			  ncp_proto_buf, sizeof(ncp_proto_buf),
			  "<span style='color:#f87171'><b>v%u != v%u (UPDATE NCP!)</b></span>",
			  (unsigned)GeminiBridge::getNcpProtocolVersion(),
			  (unsigned)GEMINI_PROTOCOL_VERSION);
		}

		snprintf(
		  ncp_status_buf, sizeof(ncp_status_buf),
		  "<br><b><i>C6 NCP uptime:</i></b> %lu dni %02lu:%02lu:%02lu (%lu seconds)"
		  "<br><b><i>Gemini UART:</i></b> %s <b>|</b> "
		  "drops: %lu <b>|</b> crc_err: %lu <b>|</b> rx_to: %lu <b>|</b> lost: %lu",
		  c6_uptime_d, c6_uptime_h, c6_uptime_m, c6_uptime_ss, c6_uptime_s,
		  ncp_proto_buf,
		  (unsigned long)GeminiBridge::getQueueDropCount(),
		  (unsigned long)GeminiBridge::getCrcErrorCount(),
		  (unsigned long)GeminiBridge::getRxTimeoutCount(),
		  (unsigned long)GeminiBridge::getLinkLostCount());
		}
#endif

		char config_usage_buf[192] = {};
		Z2S_configUsageHtml(config_usage_buf, sizeof(config_usage_buf));

		char restart_buf[128];
		Z2S_restartInfoText(restart_buf, sizeof(restart_buf), true);

		// only for some starts after the gateway was in config mode
		char config_mode_buf[128] = {};
		{
			char text[80];
			if (Z2S_configModeText(text, sizeof(text)))
				snprintf(config_mode_buf, sizeof(config_mode_buf),
				         "<br><b><i>Last config mode:</i></b> %s", text);
		}

		// only when it is in use, so the status looks the same without it
		char suplan_buf[200] = {};
#if Z2S_ENABLE_SUPLAN
		{
			bool suplan_failed = false;
			if (Z2S_suplanEnabled(&suplan_failed) || suplan_failed ||
			    Z2S_suplanRunning()) {
				char suplan_status[160];
				Z2S_suplanStatusText(suplan_status, sizeof(suplan_status));
				snprintf(suplan_buf, sizeof(suplan_buf),
				         "<br><b><i>SupLAN:</i></b> %s", suplan_status);
			}
		}
#endif

		log_i("\n\rcurrent time %s\n\r", current_time_buffer);

		// GUI cost: open windows and the control text buffers (str_buf),
		// which only grow until restart
		Z2S_GuiStrStats gui_str;
		{
			Z2S_UiLockGuard ui_lock;
			gui_str = z2s_gui_str_stats;
		}
		const unsigned gui_windows =
		  ESPUI.WebSocket() ? (unsigned)ESPUI.WebSocket()->count() : 0;

		snprintf_P(
		  buf, buf_max_len,
		  "<b><i>FreeHeap:</b></i> %u B <b>| <i>MinimalFreeHeap"
		  ":</b></i> %u B <b>| <i>MaxAllocHeap:</b></i> %u B<b>| <i>CPU usage:"
		  "</b></i> %4.1f %%<br><br>"
		  "<b><i>Total PSRAM:</b></i> %u B <b>| <i>Free PSRAM:</b></i> %u B<br>"
		  "<b><i>Local time:</i></b> %s%s"
		  "<br><b><i>Supla uptime:</i></b> "
		  "%lu dni %02lu:%02lu:%02lu (%lu seconds)"
		  "%s"
		  "<br><b><i>Last restart:</i></b> %s%s"
		  "<br><b><i>Saved channel states:</i></b> %s"
		  "<br><b><i>Supla config:</i></b> %s%s"
		  "<br><b><i>GUI:</i></b> %u window(s) open (max %u) <b>|</b> "
		  "text buffers %lu, %lu B",
		  ESP.getFreeHeap(), ESP.getMinFreeHeap(),
		  ESP.getMaxAllocHeap(), GatewayTaskInfo.getCpuUsage(),
		  ESP.getPsramSize(), ESP.getFreePsram(),
		  current_time_buffer, solar_info_buffer,
		  Supla_uptime_d, Supla_uptime_h, Supla_uptime_m, Supla_uptime_ss,
		  Supla_uptime_s, ncp_status_buf
		  , restart_buf, config_mode_buf
		  , Z2S_stateRestoreStatusText()
		  , config_usage_buf
		  , suplan_buf
		  , gui_windows, (unsigned)guiMaxWsClients()
		  , (unsigned long)gui_str.buffers, (unsigned long)gui_str.bytes
		);
	}
}

/*****************************************************************************/

void enableControlStyle(uint16_t control_id, bool enable) {

	ESPUI.setEnabled(control_id, enable);
	if (enable) {

		ESPUI.setPanelStyle(control_id, ";");
	} else {

		ESPUI.setPanelStyle(control_id, disabledstyle);
	}
}

/*****************************************************************************/

void updateLabel_P(Control::ControlId_t id, const char *value) {

	ESPUI.updateLabel(id, value);
}

void updateLabel_C(Control::ControlId_t id, const char *value) {

	ESPUI.updateLabel(id, value);
}

/*****************************************************************************/

// "Status LED now: ..." plus an optional message in front
static void fillStatusLedInfo(char *buf, size_t buf_size, const char *msg) {

	static const char *const led_type_names[] = {
	  "RGB (WS2812)", "plain, on = HIGH", "plain, on = LOW", "none" };

	if (_status_led_pin < 0)
		snprintf(buf, buf_size, "%s%sStatus LED now: off", msg ? msg : "",
		         msg ? "<br>" : "");
	else
		snprintf(
		  buf, buf_size, "%s%sStatus LED now: GPIO%ld, %s", msg ? msg : "",
		  msg ? "<br>" : "", (long)_status_led_pin,
		  led_type_names[_status_led_type & 0x03]);
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
// "C6 link now: ..." plus an optional message in front
static void fillNcpPinsInfo(char *buf, size_t buf_size, const char *msg) {

	snprintf(
	  buf, buf_size,
	  "%s%sC6 link now: TX GPIO%ld, RX GPIO%ld%s", msg ? msg : "",
	  msg ? "<br>" : "", (long)_ncp_pin_tx, (long)_ncp_pin_rx,
	  _zigbee_ncp_disabled ? " (not used - running without Zigbee)" :
	  ((_ncp_pin_tx == 19) || (_ncp_pin_tx == 20) || (_ncp_pin_rx == 19) ||
	   (_ncp_pin_rx == 20)) ? " - the S3's USB pins, USB is off while the link runs" :
	  "");
}
#endif

#if defined(USE_GEMINI_PROTOCOL_HOST) || !CONFIG_IDF_TARGET_ESP32S3
static const char *c6AntennaName(int8_t mode) {

	switch (mode) {
		case GEMINI_C6_ANT_BUILTIN: return "built-in (ceramic)";
		case GEMINI_C6_ANT_NONE:    return "not a XIAO C6 - GPIO3/14 not driven";
		default:                    return "external (U.FL)";
	}
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
static const char *c6LedTypeName(int8_t type) {

	switch (type) {
		case GEMINI_C6_LED_RGB:        return "RGB (WS2812)";
		case GEMINI_C6_LED_PLAIN_HIGH: return "plain, on = HIGH";
		case GEMINI_C6_LED_PLAIN_LOW:  return "plain, on = LOW";
		default:                       return "none";
	}
}

// A C6 GPIO the S3 lets the C6 LED use. The C6 checks again (flash pins,
// pins its drivers hold) and refuses the rest.
static bool c6LedPinOk(int32_t pin, int32_t antenna) {

	if ((pin < 0) || (pin >= GEMINI_C6_GPIO_COUNT))
		return false;
	if ((pin == GEMINI_C6_USB_DM_PIN) || (pin == GEMINI_C6_USB_DP_PIN) ||
	    (pin == GEMINI_C6_BOOT_PIN))
		return false;
	if ((antenna != GEMINI_C6_ANT_NONE) &&
	    ((pin == GEMINI_C6_RF_SWITCH_PWR_PIN) || (pin == GEMINI_C6_ANT_SELECT_PIN)))
		return false;
	if ((pin == GeminiBridge::getNcpLinkPinTx()) ||
	    (pin == GeminiBridge::getNcpLinkPinRx()))
		return false;
	return true;
}
#endif

// "C6 antenna now: ..." (S3: and the C6 LED) plus an optional message in front
static void fillC6BoardInfo(char *buf, size_t buf_size, const char *msg) {

#if defined(USE_GEMINI_PROTOCOL_HOST)
	const char *state   = "";
	bool        applied = false;

	if (_zigbee_ncp_disabled)
		state = "Not used - running without Zigbee";
	else if (!Zigbee.started())
		state = "Sent to the C6 when the link comes up";
	else if (GeminiBridge::getNcpProtocolVersion() < GEMINI_PROTOCOL_V_BOARD)
		state = "Not applied - the C6 NCP needs 1.5.1 or newer "
		        "(until then: U.FL, LED unused)";
	else
		applied = true;

	char led[80];

	if (_c6_led_type == GEMINI_C6_LED_NONE)
		snprintf(led, sizeof(led), "none");
	else
		snprintf(led, sizeof(led), "%s on GPIO%ld, traffic flash %s",
		         c6LedTypeName(_c6_led_type), (long)_c6_led_pin,
		         _c6_led_traffic ? "on" : "off");

	snprintf(buf, buf_size, "%s%sC6 antenna %s: %s<br>C6 LED %s: %s%s%s",
	         msg ? msg : "", msg ? "<br>" : "",
	         applied ? "now" : "setting", c6AntennaName(_c6_antenna),
	         applied ? "now" : "setting", led,
	         *state ? "<br>" : "", state);
#else
	snprintf(buf, buf_size, "%s%sC6 antenna now: %s", msg ? msg : "",
	         msg ? "<br>" : "", c6AntennaName(_c6_antenna));
#endif
}
#endif

/*****************************************************************************/

#if Z2S_DIAG_ENABLED

static void GUI_updateDiagStatus(const char *message = nullptr) {

	char buf[512];
	size_t len = 0;

	if (message)
		len = snprintf(buf, sizeof(buf),
		               "<span style='color:#f87171'><b>%s</b></span><br>", message);
	len += Z2S_diagStatus(buf + len, sizeof(buf) - len, true);

	// Plain link: an ESPUI button cannot start a browser download
	if (Z2S_diagHasReport())
		snprintf(buf + len, sizeof(buf) - len,
		         "<br><a href=\"/diag/report\" download style=\"color:white;\">"
		         "<b>Download report</b></a>");

	// sent only when it changes: a redrawn link could miss a click
	const char *shown = ESPUI.getControl(diag_status_label)->getValueCstr();
	if (!shown || strcmp(shown, buf))
		ESPUI.updateLabel(diag_status_label, buf);
}

void Z2S_updateDiagGUI() {

	if (diag_status_label) GUI_updateDiagStatus();
}

static void buildDiagnosticsGUI(uint16_t gatewaytab) {

	ESPUI.addControl(
	  Control::Type::Separator, "Diagnostics", empty_str, Control::Color::None,
	  gatewaytab);

	auto diag_panel = ESPUI.addControl(
	  Control::Type::Label, "Diagnostic mode - records the log for a problem "
	  "report", empty_str, Control::Color::Dark, gatewaytab);
	ESPUI.setElementStyle(diag_panel, clearLabelStyle);
	ESPUI.setPanelWide(diag_panel, true);

	diag_status_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, empty_str, Control::Color::Dark,
	  diag_panel);
	ESPUI.reserveValue(diag_status_label, 511);
	ESPUI.setElementStyle(
	  diag_status_label,
	  "width: calc(100% - 10px); margin: 0 5px 10px 5px; "
	  "background-color: unset; text-align: left;");

	diag_hours_selector = ESPUI.addControl(
	  Control::Type::Select, "Turn off after", (long int)Z2S_DIAG_HOURS_DEFAULT,
	  Control::Color::Dark, diag_panel, generalCallback);
	ESPUI.addControl(
	  Control::Type::Option, "2 hours", (long int)2, Control::Color::None,
	  diag_hours_selector);
	ESPUI.addControl(
	  Control::Type::Option, "8 hours", (long int)8, Control::Color::None,
	  diag_hours_selector);
	ESPUI.addControl(
	  Control::Type::Option, "24 hours", (long int)24, Control::Color::None,
	  diag_hours_selector);
	ESPUI.setElementStyle(
	  diag_hours_selector,
	  "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");

	static const struct {
		const char *label;
		uint32_t flag;
	} buttons[] = {
	  {"Start", GUI_CB_DIAG_START_FLAG},
	  {"Restart and record", GUI_CB_DIAG_RESTART_FLAG},
	  {"Stop", GUI_CB_DIAG_STOP_FLAG},
	  {"Delete report", GUI_CB_DIAG_DELETE_FLAG},
	};
	for (const auto &button : buttons) {
		auto id = ESPUI.addControl(
		  Control::Type::Button, empty_str, button.label, Control::Color::Dark,
		  diag_panel, gatewayCallback, (void *)button.flag);
		ESPUI.setElementStyle(
		  id, "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");
	}

	GUI_updateDiagStatus();
}

#endif  // Z2S_DIAG_ENABLED

/*****************************************************************************/
/* Settings panels of the Gateway tab: a field, its button at the right end   */
/* of the row and the explanation in a line below.                            */

static uint16_t addSettingsPanel(const char *title, uint16_t tab_id) {

	auto panel_id = ESPUI.addControl(
	  Control::Type::Label, title, empty_str, Control::Color::Dark, tab_id);
	ESPUI.setElementStyle(panel_id, settingsEmptyLabelStyle);
	ESPUI.setPanelWide(panel_id, true);
	return panel_id;
}

// The text is not copied: pass a literal, or fill it with updateLabel().
static uint16_t addSettingsHint(
  const char *text, uint16_t parent_id,
  const char *style = settingsHintStyle) {

	auto label_id = ESPUI.addControl(
	  Control::Type::Label, empty_str, text, Control::Color::None, parent_id);
	ESPUI.setElementStyle(label_id, style);
	return label_id;
}

static const char *gatewayPasswordHint() {

	return Z2S_authHasPassword()
	  ? "<b>A password is set</b> for the web GUI and telnet. Saving another "
	    "one, or removing it, logs out every browser."
	  : "<b>No password is set:</b> anyone in your network can change this "
	    "gateway. Use 6-32 characters. After saving, every browser and telnet "
	    "ask for it. If you forget it, set a new one on the configuration page "
	    "(hold BOOT for 5 s).";
}

static void addSettingsButton(const char *text, uint16_t parent_id, int flag,
                              const char *style = settingsButtonStyle) {

	auto button_id = ESPUI.addControl(
	  Control::Type::Button, empty_str, text, Control::Color::Dark, parent_id,
	  gatewayCallback, (void *)(intptr_t)flag);
	ESPUI.setElementStyle(button_id, style);
}

static void addSettingsSaveButton(uint16_t parent_id, int flag) {

	addSettingsButton("Save", parent_id, flag);
}

#if defined(USE_GEMINI_PROTOCOL_HOST) || !CONFIG_IDF_TARGET_ESP32S3
static uint16_t addC6AntennaSelector(uint16_t parent_id) {

	auto selector_id = ESPUI.addControl(
	  Control::Type::Select, "C6 antenna (XIAO C6)",
	  (long int)_c6_antenna, Control::Color::Dark, parent_id, generalCallback);

	ESPUI.addControl(
	  Control::Type::Option, "External (U.FL)",
	  (long int)GEMINI_C6_ANT_EXTERNAL, Control::Color::None,
	  selector_id);
	ESPUI.addControl(
	  Control::Type::Option, "Built-in (ceramic)",
	  (long int)GEMINI_C6_ANT_BUILTIN, Control::Color::None,
	  selector_id);
	ESPUI.addControl(
	  Control::Type::Option, "Not a XIAO C6 (GPIO3/14 free)",
	  (long int)GEMINI_C6_ANT_NONE, Control::Color::None,
	  selector_id);

	return selector_id;
}

static void addC6BoardInfoLabel(uint16_t parent_id) {

	char board_info[320];
	fillC6BoardInfo(board_info, sizeof(board_info), nullptr);

	// addControl() keeps the value pointer - copy the text with updateLabel()
	c6_board_info_label = addSettingsHint(empty_str, parent_id);
	ESPUI.updateLabel(c6_board_info_label, board_info);
}
#endif

void buildGatewayTabGUI() {

	Z2S_LOCAL_BUF(char, general_purpose_gui_buffer, GATEWAY_STATUS_SIZE,
	              GATEWAY_STATUS_SIZE);

	auto gatewaytab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, "Gateway", Control::Color::Dark,
	  Control::noParent, generalCallback);

	gui_cmd_hidden_response_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0,
	  Control::Color::Dark, gatewaytab, hiddenNumberCallback);

	ESPUI.setPanelStyle(gui_cmd_hidden_response_number, "display: none;");

	ESPUI.addControl(
	  Control::Type::Separator, "General information", empty_str,
	  Control::Color::None, gatewaytab);

	fillGatewayGeneralnformation(general_purpose_gui_buffer, 768);

	gateway_general_info = ESPUI.addControl(
  	Control::Type::Label, empty_str, empty_str, Control::Color::Dark,
   	gatewaytab);
	// Filled from a 768 B buffer; reserved once so updates never move it.
	ESPUI.reserveValue(gateway_general_info, 767);
 	ESPUI.updateLabel(gateway_general_info, general_purpose_gui_buffer);

	ESPUI.setElementStyle(
	  gateway_general_info,
	  "color:white;text-align: justify; font-family:tahoma;"
	  " background-color: unset; font-size: 4 px; font-style: normal;"
	  " font-weight: normal;");

	ESPUI.setPanelWide(gateway_general_info, true);

	fillMemoryUptimeInformation(general_purpose_gui_buffer, GATEWAY_STATUS_SIZE);
 	
	ESPUI.addControl(
  	Control::Type::Separator, "Status", empty_str, Control::Color::None,
  	gatewaytab);
 	gateway_memory_info = ESPUI.addControl(
  	Control::Type::Label, empty_str, empty_str, Control::Color::Dark,
  	gatewaytab);
	// Refreshed periodically from a buffer of this size.
	ESPUI.reserveValue(gateway_memory_info, GATEWAY_STATUS_SIZE - 1);
 	ESPUI.updateLabel(gateway_memory_info, general_purpose_gui_buffer);

	ESPUI.setElementStyle(
	  gateway_memory_info,
	  "color:white;text-align: justify; font-family:tahoma;"
	  "background-color: unset; font-size: 8 px; font-style: normal; "
	  "font-weight: normal;");
	ESPUI.setPanelWide(gateway_memory_info, true);

#if Z2S_DIAG_ENABLED
	buildDiagnosticsGUI(gatewaytab);
#endif

	// --- Gateway settings
	auto gateway_settings_panel = addSettingsPanel("Gateway settings", gatewaytab);

	gateway_mdns_name_text = ESPUI.addControl(
	  Control::Type::Text, "Local mDNS name", empty_str, Control::Color::Dark,
	  gateway_settings_panel, generalCallback);
	ESPUI.setElementStyle(gateway_mdns_name_text, settingsFieldStyle);

	addSettingsSaveButton(gateway_settings_panel, GUI_CB_SAVE_MDNS_NAME_FLAG);

	gateway_mdns_name_info_label = addSettingsHint(
	  gateway_mdns_name_hint, gateway_settings_panel);

	gateway_extra_host_text = ESPUI.addControl(
	  Control::Type::Text, "Extra allowed host name", empty_str,
	  Control::Color::Dark, gateway_settings_panel, generalCallback);
	ESPUI.setElementStyle(gateway_extra_host_text, settingsFieldStyle);

	addSettingsSaveButton(gateway_settings_panel, GUI_CB_SAVE_EXTRA_HOST_FLAG);

	addSettingsHint(
	  "Only for your own DNS name or a reverse proxy; * = any name. "
	  "The IP address and .local names always work.", gateway_settings_panel);

	gateway_solar_location_text = ESPUI.addControl(
	  Control::Type::Text, "Solar location", empty_str, Control::Color::Dark,
	  gateway_settings_panel, generalCallback);
	ESPUI.setElementStyle(gateway_solar_location_text, settingsFieldStyle);

	addSettingsSaveButton(
	  gateway_settings_panel, GUI_CB_SAVE_SOLAR_LOCATION_FLAG);

	addSettingsHint(
	  "Latitude, longitude, time zone (h), EU summer time (1/0), for example "
	  "52.41,16.93,1,1. Empty = off.", gateway_settings_panel);

	auto_connection_reset_timeout_number = ESPUI.addControl(
	  Control::Type::Number, "Connection timeout (s)", (long int)0,
	  Control::Color::Dark, gateway_settings_panel, generalMinMaxCallback,
	  (void *)3600);
	ESPUI.setElementStyle(
	  auto_connection_reset_timeout_number, settingsFieldStyle);

	addSettingsSaveButton(gateway_settings_panel, GUI_CB_ACR_TIMEOUT_FLAG);

	addSettingsHint(
	  "Automatic reset after this long without a connection. 0 = off.",
	  gateway_settings_panel);

#if !defined(USE_GEMINI_PROTOCOL_HOST) && !CONFIG_IDF_TARGET_ESP32S3
	// A standalone C6 has only the antenna to set, so it gets no own panel.
	c6_antenna_selector = addC6AntennaSelector(gateway_settings_panel);
	ESPUI.setElementStyle(c6_antenna_selector, settingsFieldStyle);

	addSettingsSaveButton(gateway_settings_panel, GUI_CB_SAVE_C6_BOARD_FLAG);
	addC6BoardInfoLabel(gateway_settings_panel);
#endif

	use_new_at_model_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "New AT model for smart buttons", (long int)0,
	  Control::Color::Dark, gateway_settings_panel, gatewayCallback,
	  (void *)GUI_CB_USE_NEW_AT_FLAG);
	ESPUI.setElementStyle(use_new_at_model_switcher, settingsSwitcherStyle);

	addSettingsHint(
	  "Newly added buttons become action triggers with Cloud and local "
	  "actions.", gateway_settings_panel, settingsSwitcherHintStyle);

	// --- Security
	{
		auto security_panel = addSettingsPanel("Security", gatewaytab);

		password_text = ESPUI.addControl(
		  Control::Type::Text, "New password",
		  empty_str, Control::Color::Dark, security_panel, generalCallback);
		ESPUI.setInputType(password_text, "password");
		ESPUI.setElementStyle(password_text, settingsPairFieldStyle);

		password_repeat_text = ESPUI.addControl(
		  Control::Type::Text, "Repeat it", empty_str,
		  Control::Color::Dark, security_panel, generalCallback);
		ESPUI.setInputType(password_repeat_text, "password");
		ESPUI.setElementStyle(password_repeat_text, settingsPairFieldStyle);

		addSettingsButton("Save", security_panel, GUI_CB_SAVE_PASSWORD_FLAG);
		addSettingsButton("Remove", security_panel, GUI_CB_REMOVE_PASSWORD_FLAG);

		password_info_label = addSettingsHint(
		  gatewayPasswordHint(), security_panel);

#ifdef USE_TELNET_CONSOLE
		telnet_switcher = ESPUI.addControl(
		  Control::Type::Switcher, "Telnet console",
		  (long int)(Z2S_telnetEnabled() ? 1 : 0), Control::Color::Dark,
		  security_panel, gatewayCallback, (void *)GUI_CB_TELNET_FLAG);
		ESPUI.setElementStyle(telnet_switcher, settingsSwitcherStyle);

		addSettingsHint(
		  "Port 23. It asks for the gateway password, or for its own if only "
		  "that is set.", security_panel, settingsSwitcherHintStyle);
#endif
	}

	// --- Gateway Link
	Z2S_buildLinkWebGUI(gatewaytab);

#if defined(USE_GEMINI_PROTOCOL_HOST)
	// --- C6 coprocessor
	{
		auto c6_panel = addSettingsPanel("C6 coprocessor", gatewaytab);

		zigbee_ncp_disabled_switcher = ESPUI.addControl(
		  Control::Type::Switcher, "Run without Zigbee coprocessor (C6 NCP)",
		  (long int)0, Control::Color::Dark, c6_panel, gatewayCallback,
		  (void *)GUI_CB_ZIGBEE_NCP_MODE_FLAG);
		ESPUI.setElementStyle(
		  zigbee_ncp_disabled_switcher, settingsSwitcherStyle);

		addSettingsHint(
		  "Supla device only, the link to the C6 is not used. "
		  "Requires restart.", c6_panel, settingsSwitcherHintStyle);

		int32_t ncp_tx = Z2S_DEFAULT_NCP_PIN_TX;
		int32_t ncp_rx = Z2S_DEFAULT_NCP_PIN_RX;

		Supla::Storage::ConfigInstance()->getInt32(Z2S_NCP_PIN_TX, &ncp_tx);
		Supla::Storage::ConfigInstance()->getInt32(Z2S_NCP_PIN_RX, &ncp_rx);

		ncp_pin_tx_number = ESPUI.addControl(
		  Control::Type::Number, "C6 link TX GPIO", (long int)ncp_tx,
		  Control::Color::Dark, c6_panel, generalMinMaxCallback,
		  (void *)(SOC_GPIO_PIN_COUNT - 1));
		ESPUI.setElementStyle(ncp_pin_tx_number, settingsHalfFieldStyle);

		ncp_pin_rx_number = ESPUI.addControl(
		  Control::Type::Number, "C6 link RX GPIO", (long int)ncp_rx,
		  Control::Color::Dark, c6_panel, generalMinMaxCallback,
		  (void *)(SOC_GPIO_PIN_COUNT - 1));
		ESPUI.setElementStyle(ncp_pin_rx_number, settingsHalfFieldStyle);

		addSettingsSaveButton(c6_panel, GUI_CB_SAVE_NCP_PINS_FLAG);

		addSettingsHint(
		  "TX goes to the C6's D-, RX to its D+. Requires restart.", c6_panel);

		char ncp_info[192];
		fillNcpPinsInfo(ncp_info, sizeof(ncp_info), nullptr);

		// addControl() keeps the value pointer - copy the text with updateLabel()
		ncp_pins_info_label = addSettingsHint(empty_str, c6_panel);
		ESPUI.updateLabel(ncp_pins_info_label, ncp_info);

		c6_antenna_selector = addC6AntennaSelector(c6_panel);
		ESPUI.setElementStyle(c6_antenna_selector, settingsWideFieldStyle);

		c6_led_traffic_switcher = ESPUI.addControl(
		  Control::Type::Switcher, "C6 LED: flash on Zigbee traffic",
		  (long int)(_c6_led_traffic ? 1 : 0), Control::Color::Dark,
		  c6_panel, generalCallback);
		ESPUI.setElementStyle(c6_led_traffic_switcher, settingsSwitcherStyle);

		c6_led_type_selector = ESPUI.addControl(
		  Control::Type::Select, "C6 LED type", (long int)_c6_led_type,
		  Control::Color::Dark, c6_panel, generalCallback);
		ESPUI.setElementStyle(c6_led_type_selector, settingsHalfFieldStyle);

		ESPUI.addControl(
		  Control::Type::Option, "RGB (WS2812)",
		  (long int)GEMINI_C6_LED_RGB, Control::Color::None, c6_led_type_selector);
		ESPUI.addControl(
		  Control::Type::Option, "Plain, on = HIGH",
		  (long int)GEMINI_C6_LED_PLAIN_HIGH, Control::Color::None,
		  c6_led_type_selector);
		ESPUI.addControl(
		  Control::Type::Option, "Plain, on = LOW",
		  (long int)GEMINI_C6_LED_PLAIN_LOW, Control::Color::None,
		  c6_led_type_selector);
		ESPUI.addControl(
		  Control::Type::Option, "None",
		  (long int)GEMINI_C6_LED_NONE, Control::Color::None, c6_led_type_selector);

		c6_led_pin_number = ESPUI.addControl(
		  Control::Type::Number, "C6 LED GPIO",
		  (long int)((_c6_led_pin < 0) ? GEMINI_C6_LED_DEFAULT_PIN : _c6_led_pin),
		  Control::Color::Dark, c6_panel, generalMinMaxCallback,
		  (void *)(GEMINI_C6_GPIO_COUNT - 1));
		ESPUI.setElementStyle(c6_led_pin_number, settingsHalfFieldStyle);

		// Saves the antenna and the C6 LED together
		addSettingsSaveButton(c6_panel, GUI_CB_SAVE_C6_BOARD_FLAG);

		addC6BoardInfoLabel(c6_panel);
	}
#endif

	// --- Status LED
	{
		auto status_led_panel = addSettingsPanel("Status LED", gatewaytab);

		int32_t led_pin  = Z2S_DEFAULT_STATUS_LED_PIN;
		int8_t  led_type = Z2S_STATUS_LED_TYPE_RGB;

		Supla::Storage::ConfigInstance()->getInt32(Z2S_STATUS_LED_PIN, &led_pin);
		Supla::Storage::ConfigInstance()->getInt8(Z2S_STATUS_LED_TYPE, &led_type);

		if ((led_type < Z2S_STATUS_LED_TYPE_RGB) ||
		    (led_type > Z2S_STATUS_LED_TYPE_NONE))
			led_type = Z2S_STATUS_LED_TYPE_RGB;

		status_led_type_selector = ESPUI.addControl(
		  Control::Type::Select, "Status LED type", (long int)led_type,
		  Control::Color::Dark, status_led_panel, generalCallback);
		ESPUI.setElementStyle(status_led_type_selector, settingsHalfFieldStyle);

		ESPUI.addControl(
		  Control::Type::Option, "RGB (WS2812)",
		  (long int)Z2S_STATUS_LED_TYPE_RGB, Control::Color::None,
		  status_led_type_selector);
		ESPUI.addControl(
		  Control::Type::Option, "Plain, on = HIGH",
		  (long int)Z2S_STATUS_LED_TYPE_PLAIN_HIGH, Control::Color::None,
		  status_led_type_selector);
		ESPUI.addControl(
		  Control::Type::Option, "Plain, on = LOW",
		  (long int)Z2S_STATUS_LED_TYPE_PLAIN_LOW, Control::Color::None,
		  status_led_type_selector);
		ESPUI.addControl(
		  Control::Type::Option, "None",
		  (long int)Z2S_STATUS_LED_TYPE_NONE, Control::Color::None,
		  status_led_type_selector);

		status_led_pin_number = ESPUI.addControl(
		  Control::Type::Number, "Status LED GPIO",
		  (long int)((led_pin < 0) ? 0 : led_pin), Control::Color::Dark,
		  status_led_panel, generalMinMaxCallback,
		  (void *)(SOC_GPIO_PIN_COUNT - 1));
		ESPUI.setElementStyle(status_led_pin_number, settingsHalfFieldStyle);

		addSettingsSaveButton(status_led_panel, GUI_CB_SAVE_STATUS_LED_FLAG);

		char led_info[160];
		fillStatusLedInfo(led_info, sizeof(led_info), nullptr);

		// addControl() keeps the value pointer - copy the text with updateLabel()
		status_led_info_label = addSettingsHint(empty_str, status_led_panel);
		ESPUI.updateLabel(status_led_info_label, led_info);
	}

	// --- Recovery
	{
		auto recovery_panel = addSettingsPanel("Recovery", gatewaytab);

		force_config_switcher = ESPUI.addControl(
		  Control::Type::Switcher, "Force config mode on next restart",
		  (long int)0, Control::Color::Dark, recovery_panel, gatewayCallback,
		  (void *)GUI_CB_FORCE_CONFIG_FLAG);
		ESPUI.setElementStyle(force_config_switcher, settingsSwitcherStyle);

		// same as telnet RESTART-INFO CLEAR
		addSettingsButton(
		  "Clear restart counters", recovery_panel, GUI_CB_CLEAR_RESTARTS_FLAG,
		  settingsWideButtonStyle);

		// Supla identity restore (same as telnet CONFIG-RESTORE-IDENTITY)
		identity_guid_text = ESPUI.addControl(
		  Control::Type::Text, "Supla identity: GUID (32 hex digits)",
		  empty_str, Control::Color::Dark, recovery_panel, generalCallback);
		ESPUI.setElementStyle(identity_guid_text, settingsWideFieldStyle);

		identity_authkey_text = ESPUI.addControl(
		  Control::Type::Text, "AuthKey (32 hex digits)", empty_str,
		  Control::Color::Dark, recovery_panel, generalCallback);
		ESPUI.setInputType(identity_authkey_text, "password");
		ESPUI.setElementStyle(identity_authkey_text, settingsWideFieldStyle);

		identity_confirm_text = ESPUI.addControl(
		  Control::Type::Text, "Type RESTORE to confirm", empty_str,
		  Control::Color::Dark, recovery_panel, generalCallback);
		ESPUI.setElementStyle(identity_confirm_text, settingsFieldStyle);

		addSettingsButton(
		  "Restore", recovery_panel, GUI_CB_RESTORE_IDENTITY_FLAG);

		identity_result_label = addSettingsHint(
		  "GUID and AuthKey come from a backup. Restoring replaces them and "
		  "restarts: the gateway comes back as the Supla Cloud device of that "
		  "identity.", recovery_panel);
	}

	auto build_gateway_switcher = addClearLabel(
	  "Select GUI tabs (requires restart)", gatewaytab);
	addEmptyLineLabel(build_gateway_switcher);

	uint16_t gui_build_control_flags = _gui_build_flags ? _gui_build_flags :
	  Z2S_getGUIBuildControlFlags((gui_modes_t)_enable_gui_on_start);

	for (uint8_t gui_build_flag_bit = 1; gui_build_flag_bit < 12;
	     gui_build_flag_bit++) {

		ESPUI.addControl(
		  Control::Type::Switcher, GUI_BUILD_FLAGS_NAMES[gui_build_flag_bit],
		  (gui_build_control_flags & (1 << gui_build_flag_bit)) ? (long)1 :
		  (long)0, Control::Color::Dark, build_gateway_switcher,
		  switchGUIBuildFlagCallback, (void *)gui_build_flag_bit);
	}
#if Z2S_ENABLE_LUA
	// Lua tab + engine together (NVS z2s_lua/enabled, read at boot)
	ESPUI.addControl(
	  Control::Type::Switcher, "Lua scripting",
	  Z2S_LuaEngine::instance().isEnabled() ? (long)1 : (long)0,
	  Control::Color::Dark, build_gateway_switcher, switchLuaEnabledCallback);
#endif
#if Z2S_ENABLE_SUPLAN
	ESPUI.addControl(
	  Control::Type::Switcher, "SupLAN (experimental)",
	  Z2S_suplanEnabled() ? (long)1 : (long)0,
	  Control::Color::Dark, build_gateway_switcher, switchSuplanCallback);
#endif
	addEmptyLineLabel(build_gateway_switcher);

	gui_start_delay_number = ESPUI.addControl(
	  Control::Type::Number, "GUI start delay (s)", (long int)0,
	  Control::Color::Dark, build_gateway_switcher, generalMinMaxCallback,
	  (void *)3600);

	auto gui_start_delay_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save",
	  Control::Color::Dark, build_gateway_switcher, gatewayCallback,
	  (void *)GUI_CB_GUI_DELAY_FLAG);

	ESPUI.setElementStyle(
	  gui_start_delay_number,
	  "width: 72%; min-width: 200px; margin: 0 2% 10px 0;");

	ESPUI.setElementStyle(
	  gui_start_delay_save_button,
	  "width: 22%; min-width: 80px; margin: 0 0 10px 2%;");

	auto web_ota_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Gateway Update Center",
	  Control::Color::Dark, gatewaytab);

#if defined(USE_GEMINI_PROTOCOL_HOST)
	if (!_zigbee_ncp_disabled)
#endif
	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Upload Zigbee OTA file",
	  Control::Color::Alizarin, web_ota_button);

	addEmptyLineLabel(web_ota_button);

	save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Restart gateway", Control::Color::Dark,
	  web_ota_button, gatewayCallback, (void *)GUI_CB_GUI_RESTART_FLAG);

	ESPUI.updateNumber(gui_start_delay_number, _gui_start_delay);
	ESPUI.updateNumber(
	  auto_connection_reset_timeout_number, _auto_connection_reset_timeout);
	ESPUI.updateText(gateway_mdns_name_text, GatewayMDNSLocalName);
	Z2S_loadGuiExtraHost();
	ESPUI.updateText(gateway_extra_host_text, s_gui_extra_host);
	
	char solar_csv_buf[40] = {};
	Z2S_Solar::formatCsv(solar_csv_buf, sizeof(solar_csv_buf));
	ESPUI.updateText(gateway_solar_location_text, solar_csv_buf);
	
	ESPUI.updateNumber(force_config_switcher, _force_config_on_start);
	ESPUI.updateNumber(use_new_at_model_switcher, _use_new_at_model);

#if defined(USE_GEMINI_PROTOCOL_HOST)
	int8_t ncp_mode = Z2S_ZIGBEE_NCP_MODE_C6;
	Supla::Storage::ConfigInstance()->getInt8(Z2S_ZIGBEE_NCP_MODE, &ncp_mode);
	ESPUI.updateNumber(
	  zigbee_ncp_disabled_switcher,
	  (ncp_mode == Z2S_ZIGBEE_NCP_MODE_NONE) ? 1 : 0);
#endif
}

/*****************************************************************************/

void buildCredentialsGUI() {

	char general_purpose_gui_buffer[512] = {};

	char *working_str_ptr = "WiFi & Supla credentials";
	auto wifitab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, working_str_ptr,
	  Control::Color::Dark, Control::noParent);

	wifi_ssid_text = ESPUI.addControl(
	  Control::Type::Text, "SSID (max 32 characters)", empty_str,
	  Control::Color::Dark, wifitab, textCallback);
	//ESPUI.getControl(wifi_ssid_text)->reserve(33);

	wifi_pass_text = ESPUI.addControl(
	  Control::Type::Text, "Password", empty_str,
	  Control::Color::Dark, wifitab, textCallback);
	//ESPUI.getControl(wifi_pass_text)->reserve(16);

	ESPUI.setInputType(wifi_pass_text, "password");

	Supla_server = ESPUI.addControl(
	  Control::Type::Text, "Supla server", empty_str,
	  Control::Color::Dark, wifitab, textCallback);
	//ESPUI.getControl(Supla_server)->reserve(17);

	Supla_email = ESPUI.addControl(
	  Control::Type::Text, "Supla email", empty_str,
	  Control::Color::Dark, wifitab, textCallback);
	//ESPUI.getControl(Supla_email)->reserve(28);

	Supla_skip_certificate_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "Skip CA certificate check", (long int)0,
	  Control::Color::Dark, wifitab, generalCallback);

	working_str_ptr = "Save";
	save_button = ESPUI.addControl(
	  Control::Type::Button, "Save", working_str_ptr,
	  Control::Color::Dark, wifitab, enterWifiDetailsCallback,
	  (void *)GUI_CB_SAVE_FLAG);

	working_str_ptr = "Save & Restart";
	auto save_n_restart_button = ESPUI.addControl(
	  Control::Type::Button, "Save & Restart", working_str_ptr,
	  Control::Color::Dark, save_button, enterWifiDetailsCallback,
	  (void *)GUI_CB_RESTART_FLAG);

	save_label = ESPUI.addControl(
	  Control::Type::Label, "Status", "Missing data...",
	  Control::Color::Dark, save_button);

	auto cfg = Supla::Storage::ConfigInstance();

	if (cfg) {

		if (cfg->getWiFiSSID(general_purpose_gui_buffer))
			ESPUI.updateText(wifi_ssid_text, general_purpose_gui_buffer);

		if (cfg->getSuplaServer(general_purpose_gui_buffer))
			ESPUI.updateText(Supla_server, general_purpose_gui_buffer);


		if (cfg->getEmail(general_purpose_gui_buffer))
			ESPUI.updateText(Supla_email, general_purpose_gui_buffer);

		ESPUI.updateNumber(
		  Supla_skip_certificate_switcher, _z2s_security_level == 2 ? 1 : 0);
	}
}

void buildZigbeeTabGUI() {

	char *working_str_ptr = "ZigBee settings";

	auto zigbeetab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, working_str_ptr,
	  Control::Color::Dark, Control::noParent, onZigbeeTabCallback);

	auto zigbee_settings_label = ESPUI.addControl(
	  Control::Type::Label, "ZigBee network settings", empty_str, 
		Control::Color::Dark, zigbeetab);

	ESPUI.setElementStyle(zigbee_settings_label, clearLabelStyle);

	pairing_mode_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "Pairing mode (disable/enable for 180 s)",
		(long int)0, Control::Color::Dark,zigbee_settings_label, 
		pairingSwitcherCallback, (void *)GUI_CB_PAIRING_FLAG);

	zigbee_tx_power_number = ESPUI.addControl(
	  Control::Type::Number, "ZigBee TX power (-15...20)", (long int)0,
	  Control::Color::Dark, zigbee_settings_label, generalCallback);

	auto zigbee_get_tx_power_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Read",Control::Color::Dark, 
		zigbee_settings_label, generalZigbeeCallback, (void *)GUI_CB_GET_TX_FLAG);

	auto zigbee_set_tx_power_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Update",Control::Color::Dark, 
		zigbee_settings_label, generalZigbeeCallback, (void *)GUI_CB_SET_TX_FLAG);

	zigbee_primary_channel_text = ESPUI.addControl(
	  Control::Type::Number, "ZigBee channel (11...26)", (long int)0,
	  Control::Color::Dark, zigbee_settings_label, generalCallback);

	auto zigbee_get_primary_channel_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Read",
	  Control::Color::Dark, zigbee_settings_label,
	  generalZigbeeCallback, (void *)GUI_CB_GET_PC_FLAG);
	
	auto zigbee_set_primary_channel_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Change",
	  Control::Color::Dark, zigbee_settings_label,
	  generalZigbeeCallback, (void *)GUI_CB_SET_PC_FLAG);

	zigbee_primary_channel_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, empty_str, Control::Color::Dark, 
		zigbee_settings_label);

	ESPUI.setElementStyle(zigbee_primary_channel_label, clearLabelStyle);

	working_str = three_dots_str;
	zigbee_last_binding_result_label = ESPUI.addControl(
	  Control::Type::Label, "Last binding result", working_str,
	  Control::Color::Dark, zigbeetab);

	working_str = "Enter device IEEE address";
	zigbee_installation_code_ieee_address = ESPUI.addControl(
	  Control::Type::Text, "Installation code", working_str,
	  Control::Color::Dark, zigbeetab, generalCallback);

	working_str = "Enter device installation code";
	zigbee_installation_code_str = ESPUI.addControl(
	  Control::Type::Text, empty_str, working_str,
	  Control::Color::Dark, zigbee_installation_code_ieee_address,
	  generalCallback);

	working_str_ptr = "Save installation code for single device";
	auto zigbee_set_installation_code = ESPUI.addControl(
	  Control::Type::Button, empty_str, working_str_ptr,
	  Control::Color::Dark, zigbee_installation_code_ieee_address,
	  generalZigbeeCallback, (void *)GUI_CB_SET_INSTALLATION_CODE_FLAG);

	working_str_ptr = "Clear all saved installation codes";
	auto zigbee_clear_installation_codes = ESPUI.addControl(
	  Control::Type::Button, empty_str, working_str_ptr,
	  Control::Color::Dark, zigbee_installation_code_ieee_address,
	  generalZigbeeCallback, (void *)GUI_CB_CLEAR_INSTALLATION_CODES_FLAG);

	ESPUI.addControl(
		Control::Type::Separator, "ZigBee stack factory reset",
	                 empty_str, Control::Color::None, zigbeetab);

	factory_reset_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "Enable ZigBee stack factory reset",
	  (long int)0, Control::Color::Alizarin, zigbeetab, switchCallback);

	working_str_ptr = factory_reset_disabled_str;
	factory_reset_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, working_str_ptr,
	  Control::Color::Dark, factory_reset_switcher);

	working_str_ptr = "FACTORY RESET!";
	auto factory_reset_button = ESPUI.addControl(
	  Control::Type::Button, "FACTORY RESET!", working_str_ptr,
	  Control::Color::Alizarin, zigbeetab, generalZigbeeCallback,
	  (void *)GUI_CB_FACTORY_FLAG);

	ESPUI.setElementStyle(factory_reset_label, clearLabelStyle);

	ESPUI.updateNumber(
	  pairing_mode_switcher, Zigbee.isNetworkOpen() ? 1 : 0);
}

/*****************************************************************************/

void buildDevicesTabGUI() {

	char *working_str_ptr = "ZigBee devices";
	devicestab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, working_str_ptr,
	  Control::Color::Dark, Control::noParent);

	device_selector = ESPUI.addControl(
	  Control::Type::Select, "Devices", (long int)-1,
	  Control::Color::Dark, devicestab, deviceSelectorCallback);

	ESPUI.setPanelWide(device_selector, true);

	zb_device_info_label = ESPUI.addControl(
	  Control::Type::Label, "Device info", empty_str,
	  Control::Color::Dark, devicestab);
	// Filled from a 768 B buffer (see the device selector callback).
	ESPUI.reserveValue(zb_device_info_label, 767);

	ESPUI.setElementStyle(
	  zb_device_info_label,
	  "color:white; background-color: unset; text-align: justify; "
	  "font-family:tahoma; font-size: 4 px; font-style: normal; "
	  "font-weight: normal;");

	ESPUI.setPanelWide(zb_device_info_label, true);

	device_name_text = ESPUI.addControl(
	  Control::Type::Text, "Device panel", empty_str,
	  Control::Color::Dark, devicestab, generalCallback);
	//ESPUI.getControl(device_name_text)->reserve(36);

	working_str_ptr = "&#10023; device name (local) &#10023;";
	ESPUI.setElementStyle(
	  ESPUI.addControl(
	    Control::Type::Label, empty_str, working_str_ptr,
	    Control::Color::None, device_name_text),
	  clearLabelStyle);

	working_str_ptr = "Save";
	device_name_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, working_str_ptr,
	  Control::Color::Dark, device_name_text, editDeviceCallback,
	  (void *)GUI_CB_UPDATE_DEVICE_NAME_FLAG);

	working_str_ptr = "Read Software Build ID";
	getswbuild_button = ESPUI.addControl(
	  Control::Type::Button, "Software Build ID / RSSI", working_str_ptr,
	  Control::Color::Dark, devicestab, getZigbeeDeviceQueryCallback,
	  (void *)GUI_CB_SWBUILD_FLAG);

	working_str_ptr = "Read device RSSI";
	getrssi_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, working_str_ptr,
	  Control::Color::Dark, getswbuild_button, getZigbeeDeviceQueryCallback,
	  (void *)GUI_CB_RSSI_FLAG);

	working_str = three_dots_str;
	rssilabel = ESPUI.addControl(
	  Control::Type::Label, empty_str, working_str,
	  Control::Color::Dark, getswbuild_button);

	battery_panel_label = ESPUI.addControl(
	  Control::Type::Label, "Battery panel", empty_str,Control::Color::None,
		 devicestab);

	ESPUI.setElementStyle(battery_panel_label, clearLabelStyle);

	battery_voltage_min_number = ESPUI.addControl(
	  Control::Type::Number, "V(min) x10, e.g. 28 = 2,8V", (long int)0,
		Control::Color::Dark, battery_panel_label, generalMinMaxCallback, 
		(void *)255);

	ESPUI.setElementStyle(
	  battery_voltage_min_number, "width: calc(25% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	battery_voltage_min_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save", Control::Color::Dark, 
		battery_panel_label, batteryCallback,
		(void *)GUI_CB_BATTERY_VOLTAGE_MIN_FLAG);	

	ESPUI.setElementStyle(
	  battery_voltage_min_save_button, 
		"width: 10%; min-width: 60px; margin: 0 7% 10px 3%;");

	battery_voltage_max_number = ESPUI.addControl(
	  Control::Type::Number, "V(max) x10, e.g. 33 = 3,3V", (long int)0,
	  Control::Color::Dark, battery_panel_label,
	  generalMinMaxCallback, (void *)255);

	ESPUI.setElementStyle(
	  battery_voltage_max_number, "width: calc(25% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");
	
	battery_voltage_max_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save", Control::Color::Dark, 
		battery_panel_label, batteryCallback, 
		(void *)GUI_CB_BATTERY_VOLTAGE_MAX_FLAG);

	ESPUI.setElementStyle(
	  battery_voltage_max_save_button, 
		"width: 10%; min-width: 60px; margin: 0 7% 10px 3%;");
	
	disable_battery_percentage_msg_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "<i>disable battery percentage messages</i>",
		(long int)0, Control::Color::Dark, battery_panel_label,
	  batterySwitcherCallback, (void *)GUI_CB_DISABLE_PERCENTAGE_MSG_FLAG);

	disable_battery_voltage_msg_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "<i>disable battery voltage messages</i>",
		(long int)0, Control::Color::Dark, battery_panel_label,
	  batterySwitcherCallback, (void *)GUI_CB_DISABLE_VOLTAGE_MSG_FLAG);

	ESPUI.addControl(
	  Control::Type::Separator, empty_str, empty_str,
	  Control::Color::None, devicestab);

	working_str_ptr = "Remove device with channels!";
	remove_device_and_channels_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, working_str_ptr,
	  Control::Color::Alizarin, devicestab, removeDeviceCallback,
	  (void *)GUI_CB_WITH_CHANNELS_FLAG);

	working_str_ptr = "Remove all devices with channels!!!";
	remove_all_devices_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, working_str_ptr,
	  Control::Color::Alizarin, remove_device_and_channels_button,
	  removeDeviceCallback, (void *)GUI_CB_ALL_FLAG);

	working_str = three_dots_str;
	device_status_label = ESPUI.addControl(
	  Control::Type::Label, "Status", working_str,
	  Control::Color::Alizarin, remove_device_and_channels_button);

	start_zigbee_ota_button = ESPUI.addControl(
	  Control::Type::Button, "OTA upgrade panel", "Start OTA Upgrade",
	  Control::Color::Dark, devicestab, startDeviceOTACallback);

	working_str = three_dots_str;
	zigbee_ota_status_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, working_str,
	  Control::Color::Dark, start_zigbee_ota_button);


	enableDeviceControls(false);
}

/*****************************************************************************/

void rebuildChannelsSelector(
  bool rebuild_channels_list, uint16_t channelstab = 0xFFFF) {

	if (rebuild_channels_list) {

		ESPUI.updateControlValue(channel_selector, -1);
	} else {

		channel_selector = ESPUI.addControl(
		  Control::Type::Select, "Channels", (long int)-1,
		  Control::Color::Dark, channelstab, channelSelectorCallback);

		ESPUI.setPanelWide(channel_selector, true);
	}

	if (rebuild_channels_list)
		channelSelectorCallback(
		  ESPUI.getControl(channel_selector), SL_VALUE, nullptr);
}

/*****************************************************************************/

void sbChannelCallback(BasicControl *sender, int type, void *param) {

	int16_t sb_channel_slot = sender->getValueInt();

	if (sb_channel_slot < 0) {

		ESPUI.updateText(sb_device_id_text, empty_str);
		ESPUI.updateText(sb_token_text, working_str);
		ESPUI.updateText(sb_json_payload_text, working_str);
		ESPUI.updateText(sb_json_payload_2_text, working_str);
	}

	channel_extended_data_sb_t channel_extended_data_sb = {};

	auto sbInstance = Z2S_Core::getSwitchBotRelayInstance(sb_channel_slot);

	if (sbInstance) {

		sbInstance->updateSwitchBotData(
		  channel_extended_data_sb, SB_UPDATE_DATA_SAVE_DIR);

		ESPUI.updateText(
			sb_device_id_text, channel_extended_data_sb.ble_mac_address);

		ESPUI.updateText(sb_token_text, channel_extended_data_sb.token);

		ESPUI.updateText(
			sb_json_payload_text, channel_extended_data_sb.json_payload);

		ESPUI.updateText(
			sb_json_payload_2_text, channel_extended_data_sb.json_payload_2);
	}
}

/*****************************************************************************/

void buildSwitchBotTabGUI() {

	auto sbchannelstab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, "Switchbot channels",
	  Control::Color::Dark, Control::noParent);

	sb_channel_selector = ESPUI.addControl(
	  Control::Type::Select, "Switchbot channels", (long int)-1,
	  Control::Color::Dark, sbchannelstab, sbChannelCallback);

	ESPUI.setPanelWide(sb_channel_selector, true);

	working_str = empty_str;

	sb_device_id_text = ESPUI.addControl(
	  Control::Type::Text, "Switchbot data", working_str,
	  Control::Color::Dark, sbchannelstab, generalCallback);

	addClearLabel(
	  "&#10023; Device id (without ':') &#10023;", sb_device_id_text);

	sb_token_text = ESPUI.addControl(
	  Control::Type::Text, empty_str, working_str,
	  Control::Color::Dark, sb_device_id_text, generalCallback);

	addClearLabel(
	  "&#10023; Switchbot token &#10023;", sb_device_id_text);

	sb_json_payload_text = ESPUI.addControl(
	  Control::Type::Text, empty_str, working_str,
	  Control::Color::Dark, sb_device_id_text, generalCallback);

	addClearLabel(
	  "&#10023; JSON payload (1) &#10023;", sb_device_id_text);

	sb_json_payload_2_text = ESPUI.addControl(
	  Control::Type::Text, empty_str, working_str,
	  Control::Color::Dark, sb_device_id_text, generalCallback);

	addClearLabel(
	  "&#10023; JSON payload (2) &#10023;", sb_device_id_text);

	auto sb_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save data",
	  Control::Color::Dark, sb_device_id_text, saveSwitchbotCallback);

	auto sb_panel = ESPUI.addControl(
	  Control::Type::Button, "Switchbot objects", "Add BOT (1x)",
	  Control::Color::Dark, sbchannelstab, addSwitchbotCallback,
	  (void *)GUI_CB_ADD_SB_1X_FLAG);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add BOT (2x)", Control::Color::Dark,
	  sb_panel, addSwitchbotCallback, (void *)GUI_CB_ADD_SB_2X_FLAG);

	addEmptyLineLabel(sb_panel);
	sb_status_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, three_dots_str,
	  Control::Color::Dark, sb_panel);
}

/*****************************************************************************/

void buildChannelsTabGUI() {

	auto channelstab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, "Supla channels", Control::Color::Dark,
	  Control::noParent, onChannelsTabCallback);

	rebuildChannelsSelector(false, channelstab);

	// Plain link: an ESPUI button cannot start a browser download
	auto channels_download_label = ESPUI.addControl(
	  Control::Type::Label, "Channel list",
	  "<a href=\"/channels.csv\" download style=\"color:white;\">"
	  "Download channels list (CSV)</a> - numbers, names, types and current "
	  "values of all channels, e.g. for writing Lua scripts with an AI assistant",
	  Control::Color::Dark, channelstab);
	ESPUI.setElementStyle(channels_download_label, clearLabelStyle);
	ESPUI.setPanelWide(channels_download_label, true);

	zb_channel_info_label = ESPUI.addControl(
	  Control::Type::Label, "Channel information", empty_str,
	  Control::Color::Dark, channelstab);
	// Filled from an 896 B buffer (see the channel selector callback).
	ESPUI.reserveValue(zb_channel_info_label, 895);

	ESPUI.setElementStyle(
	  zb_channel_info_label, "color:white;  background-color: unset;"
		"text-align: justify; font-family:tahoma; font-size: "
	  "4 px; font-style: normal; font-weight: normal;");
	ESPUI.setPanelWide(zb_channel_info_label, true);

	auto zb_channel_name_label = ESPUI.addControl(
	  Control::Type::Label, "Channel description panel", empty_str,
	  Control::Color::Dark, channelstab);

	ESPUI.setElementStyle(zb_channel_name_label, clearLabelStyle);

	channel_name_text = ESPUI.addControl(
	  Control::Type::Text, "Channel name (local)",
	  empty_str, Control::Color::Dark, zb_channel_name_label,
	  generalCallback);
	//ESPUI.getControl(channel_name_text)->reserve(33);

	ESPUI.setElementStyle(
		channel_name_text,"width: 40%; min-width: 220px; "
		"margin-bottom: 10px;");

	channel_name_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save", Control::Color::Dark,
	  zb_channel_name_label, editChannelCallback,
	  (void *)GUI_CB_UPDATE_CHANNEL_NAME_FLAG);

	ESPUI.setElementStyle(
		channel_name_save_button, 
		"width: 10%; min-width: 80px; margin: 0 7% 10px 3%;");

	local_channel_function_selector = ESPUI.addControl(
	  Control::Type::Select, "Select local channel function", (long int)-1,
	  Control::Color::Dark, zb_channel_name_label,
	  editChannelCallback, (void *)GUI_CB_UPDATE_LOCAL_CHANNEL_FUNCTION_FLAG);
	
	ESPUI.setElementStyle(
		local_channel_function_selector, 
		"width: 40%; min-width: 220px; margin-bottom: 10px;");

	ESPUI.setPanelWide(zb_channel_name_label, true);

	zb_channel_flags_label = ESPUI.addControl(
	  Control::Type::Label, "Channel custom flags", 
		"here you can set channel flags (changes are saved immediately)",
	  Control::Color::Dark, channelstab);

	ESPUI.setElementStyle(zb_channel_flags_label, clearLabelStyle);

	disable_channel_notifications_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "disable single channel notifications", 
		(long int)0, Control::Color::Dark, zb_channel_flags_label, 
		editChannelFlagsCallback, 
		(void *)GUI_CB_DISABLE_CHANNEL_NOTIFICATIONS_FLAG);
	
	set_sorwns_on_start_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "sensor starts in offline state<br>(NO REMOTE"
		" WAKEUP SUPPORTED)", (long int)0, Control::Color::Dark, 
		zb_channel_flags_label,editChannelFlagsCallback, 
		(void *)GUI_CB_SET_SORWNS_ON_START_FLAG);
	
	trv_auto_to_schedule_switcher = ESPUI.addControl(
	  Control::Type::Switcher, 
		"TRV AUTO mode => Supla schedule", (long int)0,Control::Color::Dark, 
		zb_channel_flags_label,editChannelFlagsCallback, 
		(void *)GUI_CB_TRV_AUTO_TO_SCHEDULE_FLAG);
	
	trv_fixed_calibration_switcher = ESPUI.addControl(
	  Control::Type::Switcher, 
		"TRV fixed correction value <br>(ignores external thermometer "
		"settings)", (long int)0,Control::Color::Dark, 
		zb_channel_flags_label, editChannelFlagsCallback, 
		(void *)GUI_CB_TRV_FIXED_CALIBRATION_FLAG);
	
	trv_auto_to_schedule_manual_switcher = ESPUI.addControl(
	  Control::Type::Switcher, 
		"TRV AUTO mode =><br>Supla schedule/manual", (long int)0, 
		Control::Color::Dark, zb_channel_flags_label, editChannelFlagsCallback, 
		(void *)GUI_CB_TRV_AUTO_TO_SCHEDULE_MANUAL_FLAG);

	trv_cooperative_childlock_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "TRV cooperative childlock", (long int)0, 
		Control::Color::Dark, zb_channel_flags_label,editChannelFlagsCallback, 
		(void *)GUI_CB_TRV_COOPERATIVE_CHILDLOCK_FLAG);
	
	enable_resend_temperature_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "Enable temperature forwarding", 
		(long int)0, Control::Color::Dark, zb_channel_flags_label,
	  editChannelFlagsCallback, (void *)GUI_CB_ENABLE_RESEND_TEMPERATURE_FLAG);

	em_sw_reverse_energy_switcher = ESPUI.addControl(
  Control::Type::Switcher, "Enable SW reverse energy (from negative power)",
  (long int)0, Control::Color::Dark, zb_channel_flags_label,
  editChannelFlagsCallback, (void *)GUI_CB_EM_SW_REVERSE_ENERGY_FLAG);

	rgbcct_invert_ct_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "Invert colour temperature (warm &#8644; cold)",
	  (long int)0, Control::Color::Dark, zb_channel_flags_label,
	  editChannelFlagsCallback, (void *)GUI_CB_RGBCCT_INVERT_CT_FLAG);

	rgbcct_dim_stops_at_min_switcher = ESPUI.addControl(
	  Control::Type::Switcher,
	  "DIM actions stop at 1% (never switch off; app, OFF and Lua still do)",
	  (long int)0, Control::Color::Dark, zb_channel_flags_label,
	  editChannelFlagsCallback, (void *)GUI_CB_RGBCCT_DIM_STOPS_AT_MIN_FLAG);

	ESPUI.setPanelWide(zb_channel_flags_label, true);

	zb_channel_timings_label = ESPUI.addControl(
	  Control::Type::Label, "Channel timings panel", "Input new value and press"
	  " Save", Control::Color::Dark, channelstab);
	
	ESPUI.setElementStyle(zb_channel_timings_label, clearLabelStyle);

	keepalive_number = ESPUI.addControl(
	  Control::Type::Number, keepalive_desc, (long int)0, Control::Color::Dark,
	  zb_channel_timings_label, generalCallback);

	keepalive_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save", Control::Color::Dark,
	  zb_channel_timings_label, editChannelCallback,
	  (void *)GUI_CB_UPDATE_KEEPALIVE_FLAG);

	ESPUI.setElementStyle(keepalive_number, "width: calc(23% - 7px); min-width: "
    "120px; margin: 0 2px 10px 5px;");  
  ESPUI.setElementStyle(keepalive_save_button, "width: calc(10% - 17px); min-width: "
    "60px; margin: 0 15px 10px 2px;");

	timeout_number = ESPUI.addControl(
	  Control::Type::Number, timeout_desc, (long int)0,
	  Control::Color::Dark, zb_channel_timings_label, generalCallback);

	timeout_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save", Control::Color::Dark,
	  zb_channel_timings_label, editChannelCallback,
	  (void *)GUI_CB_UPDATE_TIMEOUT_FLAG);

	ESPUI.setElementStyle(timeout_number, "width: calc(23% - 7px); min-width: "
    "120px; margin: 0 2px 10px 5px;");  
  ESPUI.setElementStyle(timeout_save_button, "width: calc(10% - 17px); min-width: "
    "60px; margin: 0 15px 10px 2px;");

	refresh_number = ESPUI.addControl(
	  Control::Type::Number, refresh_desc, (long int)0, Control::Color::Dark,
	  zb_channel_timings_label, generalCallback);

	refresh_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save", Control::Color::Dark,
	  zb_channel_timings_label, editChannelCallback,
	  (void *)GUI_CB_UPDATE_REFRESH_FLAG);

	ESPUI.setElementStyle(refresh_number, "width: calc(23% - 7px); min-width: "
    "120px; margin: 0 2px 10px 5px;");  
  ESPUI.setElementStyle(refresh_save_button, "width: calc(10% - 17px); min-width: "
    "60px; margin: 0 15px 10px 2px;");

	ESPUI.setPanelWide(zb_channel_timings_label, true);

	zb_channel_params_label = ESPUI.addControl(
	  Control::Type::Label, "Channel custom parameters",
	  "here you can change channel custom parameters<br>"
	  "(restart may be required!)",
	  Control::Color::Dark, channelstab);
	ESPUI.setElementStyle(zb_channel_params_label, clearLabelStyle);

  working_str = "0";
  param_1_text = ESPUI.addControl(
    Control::Type::Text, "&#10023; PARAM(1) - currently not used &#10023;", 
    working_str, Control::Color::Dark, zb_channel_params_label, 
    generalCallback);

  BasicControl* param_1_textarea = ESPUI.getControl(param_1_text);
  param_1_textarea->control_flags |= CONTROL_FLAG_TEXTAREA;
  param_1_textarea->rows = 3; 
  param_1_textarea->cols = 56;

	//param_1_textarea->reserve(256);

  param_1_save_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "Save", Control::Color::Dark,
    zb_channel_params_label, editChannelCallback,
    (void *)GUI_CB_UPDATE_PARAM_1_FLAG);

  ESPUI.setElementStyle(
		param_1_text, 
		"resize: none; width: calc(80% - 7px); min-width: 200px; "
		"margin: 0 2px 10px 5px;");

  ESPUI.setElementStyle(
		param_1_save_button, "width: calc(20% - 17px); min-width: 60px; "
		"margin: 0 15px 10px 2px;");

	addEmptyLineLabel(zb_channel_params_label);

  param_2_text = ESPUI.addControl(
    Control::Type::Text, "&#10023; PARAM(2) - currently not used &#10023;", 
    (long int)0, Control::Color::Dark, zb_channel_params_label, 
    generalCallback);

  param_2_save_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "Save", Control::Color::Dark,
    zb_channel_params_label, editChannelCallback,
    (void *)GUI_CB_UPDATE_PARAM_2_FLAG);

  ESPUI.setElementStyle(
    param_2_text, "width: calc(22% - 7px); min-width: 120px; "
    "margin: 0 2px 10px 5px;");
  ESPUI.setElementStyle(
    param_2_save_button, "width: calc(11% - 17px); min-width: 60px; "
    "margin: 0 10px 10px 2px;");

  param_3_number = ESPUI.addControl(
    Control::Type::Number, "&#10023; PARAM(3) - currently not used &#10023;", 
    (long int)0, Control::Color::Dark, zb_channel_params_label, 
    generalCallback);

  param_3_save_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "Save", Control::Color::Dark,
    zb_channel_params_label, editChannelCallback,
    (void *)GUI_CB_UPDATE_PARAM_3_FLAG);

  ESPUI.setElementStyle(
    param_3_number, "width: calc(22% - 7px); min-width: 120px; "
    "margin: 0 2px 10px 5px;");
  ESPUI.setElementStyle(
    param_3_save_button, "width: calc(11% - 17px); min-width: 60px; "
    "margin: 0 10px 10px 2px;");

  param_4_number = ESPUI.addControl(
    Control::Type::Number, "&#10023; PARAM(4) - currently not used &#10023;", 
    (long int)0, Control::Color::Dark, zb_channel_params_label, 
    generalCallback);

  param_4_save_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "Save", Control::Color::Dark,
    zb_channel_params_label, editChannelCallback,
    (void *)GUI_CB_UPDATE_PARAM_4_FLAG);

  ESPUI.setElementStyle(
    param_4_number, "width: calc(22% - 7px); min-width: 120px; "
    "margin: 0 2px 10px 5px;");
  ESPUI.setElementStyle(
    param_4_save_button, "width: calc(11% - 17px); min-width: 60px; "
    "margin: 0 10px 10px 2px;");

	ESPUI.setPanelWide(zb_channel_params_label, true);

	ESPUI.addControl(
	  Control::Type::Separator, empty_str, empty_str, Control::Color::None,
	  channelstab);

	lah_panel = ESPUI.addControl(
	  Control::Type::Button, "Local logic & channels", "Add logic gate",
	  Control::Color::Dark, channelstab, addLocalChannelCallback,
	  (void *)gui_cmd_add_logic_gate);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add virtual relay",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_virtual_relay);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add virtual binary",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_virtual_binary);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add HTTP binary",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_http_binary);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add virtual hvac",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_virtual_hvac);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add remote relay",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_remote_relay);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add remote thermometer",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_remote_thermometer);

#if Z2S_ENABLE_SUPLAN
	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add remote SUPLA channel",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_suplan_remote);
#endif

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add virtual thermhygrometer",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_virtual_thermhygrometer);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add calculated thermometer",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_calculated_thermometer);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add calculated GPM",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_calculated_gpm);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add virtual GPM",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_virtual_gpm);

	//addEmptyLineLabel(lah_panel);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local relay (GPIO)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_relay);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local hvac (GPIO)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_hvac);
	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local binary (GPIO)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_binary);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local DS18B20 (GPIO)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_ds18b20);

	onewire_pin_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)4, Control::Color::Dark,
	  lah_panel, generalCallback);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Scan 1-Wire (GPIO)",
	  Control::Color::Dark, lah_panel, scanOneWireCallback);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local HC-SR04 (GPIO)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_hcsr04);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local SHT3x (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_sht3x);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local SHT4x (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_sht4x);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local BH1750 (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_bh1750);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local MAX44009 (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_max44009);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local BME280 (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_bme280);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local BMP280 (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_bmp280);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local BME680 (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_bme680);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local SCD4x (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_scd4x);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local AHT10/AHT20 (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_ahtx0);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local AHT20+BMP280 (I2C)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_aht20_bmp280);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local ADC (GPIO)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_adc);

	ESPUI.addControl(
	  Control::Type::Button, empty_str, "Add local PWM (GPIO)",
	  Control::Color::Dark, lah_panel, addLocalChannelCallback,
	  (void *)gui_cmd_add_local_pwm);


	//addEmptyLineLabel(lah_panel);
	lah_status_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, three_dots_str,
	  Control::Color::Dark, lah_panel);

	ESPUI.setPanelWide(lah_panel, true);

	remove_channel_button = ESPUI.addControl(
	  Control::Type::Button, "Remove local channels", "Remove local channel",
	  Control::Color::Alizarin, channelstab, removeChannelCallback);

	working_str = three_dots_str;
	channel_status_label = ESPUI.addControl(
	  Control::Type::Label, "Status", working_str, Control::Color::Alizarin,
	  remove_channel_button);

	enableChannelControls(false);
}

/*****************************************************************************/

void buildClustersAttributesTab() {

  clusters_attributes_table[clusters_attributes_tab] = ESPUI.addControl(
    Control::Type::Tab, empty_str, "Clusters & Attributes",
    Control::Color::Dark, Control::noParent);

  clusters_attributes_table[clusters_attributes_device_selector] =
    ESPUI.addControl(
      Control::Type::Select, "ZigBee devices", (long int)-1,
      Control::Color::Dark,
      clusters_attributes_table[clusters_attributes_tab],
      clustersattributesdeviceSelectorCallback);

  working_str = three_dots_str;
  clusters_attributes_table[clusters_attributes_device_info_label] =
    ESPUI.addControl(
      Control::Type::Label, "Device information", working_str,
      Control::Color::Dark,
      clusters_attributes_table[clusters_attributes_tab]);

  ESPUI.setPanelWide(
    clusters_attributes_table[clusters_attributes_device_selector], false);

  uint16_t main_panel = ESPUI.addControl(
    Control::Type::Label, "ZigBee clusters command panel", empty_str,
    Control::Color::Dark, clusters_attributes_table[clusters_attributes_tab]);

  ESPUI.setPanelWide(main_panel, true);
  ESPUI.setElementStyle(main_panel, clearLabelStyle);

  // Line 1: endpoint, cluster, attribute/command, attribute/command id, attribute type
  clusters_attributes_table[device_endpoint_number] = ESPUI.addControl(
    Control::Type::Number, "endpoint", (long int)1,
    Control::Color::Dark, main_panel, endpointCallback);

  clusters_attributes_table[device_cluster_selector] = ESPUI.addControl(
    Control::Type::Select, "cluster", (long int)-1,
    Control::Color::Dark, main_panel, clusterCallback);

  clusters_attributes_table[device_attribute_id_selector] = ESPUI.addControl(
    Control::Type::Select, "attribute/command", (long int)-1,
    Control::Color::Dark, main_panel, attributeCallback);

  working_str = "0";
  clusters_attributes_table[device_attribute_id_text] = ESPUI.addControl(
    Control::Type::Text, "attribute/command id", working_str,
    Control::Color::Dark, main_panel, generalCallback);

  clusters_attributes_table[device_attribute_type_selector] = ESPUI.addControl(
    Control::Type::Select, "attribute type", (long int)-1,
    Control::Color::Dark, main_panel, datatypeCallback);

  ESPUI.setElementStyle(
    clusters_attributes_table[device_endpoint_number],
    "width: calc(9% - 10px); min-width: 65px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_cluster_selector],
    "width: calc(24% - 10px); min-width: 140px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_attribute_id_selector],
    "width: calc(27% - 10px); min-width: 160px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_attribute_id_text],
    "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_attribute_type_selector],
    "width: calc(20% - 10px); min-width: 120px; margin: 0 5px 10px 5px;");

  // Line 2: payload size (10%), attribute values (25%), attribute/payload value (65%)
  clusters_attributes_table[device_attribute_size_number] = ESPUI.addControl(
    Control::Type::Number, "payload size", (long int)0,
    Control::Color::Dark, main_panel, generalMinMaxCallback,
    (void *)MAX_ZIGBEE_PAYLOAD_SIZE);

  clusters_attributes_table[device_attribute_value_selector] = ESPUI.addControl(
    Control::Type::Select, "attribute / command values", (long int)-1,
    Control::Color::Dark, main_panel, valueCallback);

  working_str = "0";
  clusters_attributes_table[device_attribute_value_text] = ESPUI.addControl(
    Control::Type::Text,
    "value / payload - number (12 or 0x0C) or hex bytes (2 digits per byte)",
    working_str, Control::Color::Dark, main_panel, generalCallback);

  ESPUI.setElementStyle(
    clusters_attributes_table[device_attribute_size_number],
    "width: calc(10% - 10px); min-width: 80px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_attribute_value_selector],
    "width: calc(25% - 10px); min-width: 160px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_attribute_value_text],
    "width: calc(65% - 10px); min-width: 200px; margin: 0 5px 10px 5px;");

  // Line 3: minimal interval, maximal interval, delta, use manufacturer code, manufacturer code, asynchronous command
  clusters_attributes_table[device_config_min_number] = ESPUI.addControl(
    Control::Type::Number, "minimal interval", (long int)0,
    Control::Color::Dark, main_panel, generalMinMaxCallback, (void *)65535);

  clusters_attributes_table[device_config_max_number] = ESPUI.addControl(
    Control::Type::Number, "maximal interval", (long int)0,
    Control::Color::Dark, main_panel, generalMinMaxCallback, (void *)65535);

  clusters_attributes_table[device_config_delta_number] = ESPUI.addControl(
    Control::Type::Number, "delta", (long int)0,
    Control::Color::Dark, main_panel, generalMinMaxCallback, (void *)65535);

  clusters_attributes_table[manufacturer_code_switcher] = ESPUI.addControl(
    Control::Type::Switcher, "use manufacturer code",
    (long int)0, Control::Color::Dark, main_panel, generalCallback);

  clusters_attributes_table[manufacturer_code_selector] = ESPUI.addControl(
    Control::Type::Select, "manufacturer code", (long int)-1,
    Control::Color::Dark, main_panel, generalCallback);

  clusters_attributes_table[device_async_switcher] = ESPUI.addControl(
    Control::Type::Switcher, "asynchronous command", (long int)0,
    Control::Color::Dark, main_panel, generalCallback);

  ESPUI.setElementStyle(
    clusters_attributes_table[device_config_min_number],
    "width: calc(13% - 10px); min-width: 80px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_config_max_number],
    "width: calc(13% - 10px); min-width: 80px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_config_delta_number],
    "width: calc(12% - 10px); min-width: 70px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[manufacturer_code_switcher],
    "width: calc(16% - 10px); min-width: 100px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[manufacturer_code_selector],
    "width: calc(30% - 10px); min-width: 160px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_async_switcher],
    "width: calc(16% - 10px); min-width: 100px; margin: 0 5px 10px 5px;");

  // Line 4: 5 command buttons (20% each)
  clusters_attributes_table[device_read_attribute_button] = ESPUI.addControl(
    Control::Type::Button, "attribute commands", "Read attribute",
    Control::Color::Dark, main_panel, getClustersAttributesQueryCallback,
    (void *)GUI_CB_READ_ATTR_FLAG);

  clusters_attributes_table[device_read_config_button] = ESPUI.addControl(
    Control::Type::Button, empty_str, "Read config",
    Control::Color::Dark, main_panel, getClustersAttributesQueryCallback,
    (void *)GUI_CB_READ_CONFIG_FLAG);

  clusters_attributes_table[device_write_attribute_button] = ESPUI.addControl(
    Control::Type::Button, empty_str, "Write attribute",
    Control::Color::Dark, main_panel, getClustersAttributesQueryCallback,
    (void *)GUI_CB_WRITE_ATTR_FLAG);

  clusters_attributes_table[device_write_config_button] = ESPUI.addControl(
    Control::Type::Button, empty_str, "Configure reporting",
    Control::Color::Dark, main_panel, getClustersAttributesQueryCallback,
    (void *)GUI_CB_CONFIG_REPORT_FLAG);

  clusters_attributes_table[device_custom_command_button] = ESPUI.addControl(
    Control::Type::Button, empty_str, "Custom cmd",
    Control::Color::Dark, main_panel, getClustersAttributesQueryCallback,
    (void *)GUI_CB_CUSTOM_CMD_FLAG);

  ESPUI.setElementStyle(
    clusters_attributes_table[device_read_attribute_button],
    "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_read_config_button],
    "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_write_attribute_button],
    "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_write_config_button],
    "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_custom_command_button],
    "width: calc(20% - 10px); min-width: 110px; margin: 0 5px 10px 5px;");

  // Line 5: 2 response labels (50% each)
  working_str = three_dots_str;

  clusters_attributes_table[device_read_attribute_label] = ESPUI.addControl(
    Control::Type::Label, "ZigBee command result", working_str,
    Control::Color::Dark, main_panel);

  clusters_attributes_table[device_Tuya_payload_label] = ESPUI.addControl(
    Control::Type::Label, "Tuya custom cluster payload", working_str,
    Control::Color::Dark, main_panel);

  ESPUI.setElementStyle(
    clusters_attributes_table[device_read_attribute_label],
    "width: calc(50% - 10px); min-width: 200px; margin: 0 5px 10px 5px; "
    "pointer-events: none; opacity: 0.7;");
  ESPUI.setElementStyle(
    clusters_attributes_table[device_Tuya_payload_label],
    "width: calc(50% - 10px); min-width: 200px; margin: 0 5px 10px 5px; "
    "pointer-events: none; opacity: 0.7;");

  const char* legend_html =
    "<div style='text-align: left; font-size: 13px; line-height: 1.5;'>"
    "<b>Legend:</b><br>"
    "&#8226; <b>attribute/command ID</b> & <b>payload size</b>: "
    "Use <i>0x</i> prefix for hexadecimal values.<br>"
    "&#8226; <b>attribute/payload value</b>: "
    "Use <i>0x</i> for hex values or a hexstring without <i>0x</i>."
    "</div>";

  uint16_t legend_label = ESPUI.addControl(
    Control::Type::Label, empty_str, legend_html,
    Control::Color::None, main_panel);

  ESPUI.setElementStyle(legend_label,
    "width: calc(100% - 10px); margin: 5px 5px 10px 5px; "
    "background-color: transparent; border: none; box-shadow: none;");

  ESPUI.addControl(Control::Type::Option, "Select attribute type...",
    (long int)-1, Control::Color::None,
    clusters_attributes_table[device_attribute_type_selector]);

  uint32_t zigbee_datatypes_count =
    sizeof(zigbee_datatypes) / sizeof(zigbee_datatype_t);

  for (uint8_t i = 0; i < zigbee_datatypes_count; i++) {
    ESPUI.addControl(Control::Type::Option,
      zigbee_datatypes[i].zigbee_datatype_name, i, Control::Color::None,
      clusters_attributes_table[device_attribute_type_selector]);
  }

  ESPUI.addControl(Control::Type::Option, "Select manufacturer code...",
    (long int)-1, Control::Color::None,
    clusters_attributes_table[manufacturer_code_selector]);

  uint32_t zigbee_manufacturer_codes_count =
    sizeof(zigbee_manufacturer_codes) / sizeof(zigbee_manufacturer_code_t);

  for (uint8_t i = 0; i < zigbee_manufacturer_codes_count; i++) {
    ESPUI.addControl(Control::Type::Option,
      zigbee_manufacturer_codes[i].manufacturer_name,
      zigbee_manufacturer_codes[i].manufacturer_code, Control::Color::None,
      clusters_attributes_table[manufacturer_code_selector]);
  }

  enableClustersAttributesControls(false);
}

/*****************************************************************************/

void buildSonoffValveGUI(uint16_t advanced_devices_tab) {

	valve_program_selector = ESPUI.addControl(
	  Control::Type::Select, "SONOFF SWV VALVE", (long int)-1,
	  Control::Color::Dark, advanced_devices_tab, generalCallback);

	ESPUI.addControl(
	  Control::Type::Option, "Select program...", (long int)-1,
	  Control::Color::None, valve_program_selector);

	ESPUI.addControl(
	  Control::Type::Option, "Time program...", 1, Control::Color::None,
	  valve_program_selector);

	ESPUI.addControl(
	  Control::Type::Option, "Volume program...", 2, Control::Color::None,
	  valve_program_selector);

	valve_cycles_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0, Control::Color::Dark,
	  valve_program_selector, generalMinMaxCallback, (void *)100);

	addClearLabel("Valve cycles count (0-100)", valve_program_selector);

	valve_worktime_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0, Control::Color::Dark,
	  valve_program_selector, generalMinMaxCallback, (void *)86400);

	addClearLabel(
	  "Valve cycle worktime (0 s - 86400 s)", valve_program_selector);

	valve_volume_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0, Control::Color::Dark,
	  valve_program_selector, generalMinMaxCallback, (void *)6500);

	addClearLabel("Valve cycle volume (0 L - 6500 L)", valve_program_selector);

	valve_pause_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0, Control::Color::Dark,
	  valve_program_selector, generalMinMaxCallback, (void *)86400);

	addClearLabel("Valve cycle pause (0 s - 86400 s)", valve_program_selector);

	save_program_button = ESPUI.addControl(
	  Control::Type::Button, "Valve programs", "Save program",
	  Control::Color::Dark, valve_program_selector, valveCallback,
	  (void *)GUI_CB_SAVE_PROGRAM_FLAG);

	load_program_button = ESPUI.addControl(
	  Control::Type::Button, "Valve programs", "Load program",
	  Control::Color::Dark, valve_program_selector, valveCallback,
	  (void *)GUI_CB_LOAD_PROGRAM_FLAG);

	start_program_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Start program",
	  Control::Color::Dark, valve_program_selector, valveCallback,
	  (void *)GUI_CB_START_PROGRAM_FLAG);

	stop_program_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Stop program",
	  Control::Color::Dark, valve_program_selector, valveCallback,
	  (void *)GUI_CB_STOP_PROGRAM_FLAG);

	send_program_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save program in Supla channel (#1)",
	  Control::Color::Dark, valve_program_selector, valveCallback,
	  (void *)GUI_CB_SEND_PROGRAM_FLAG);

	send_program_2_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Save program in Supla channel (#2)",
	  Control::Color::Dark, valve_program_selector, valveCallback,
	  (void *)GUI_CB_SEND_PROGRAM_2_FLAG);

	valve_info_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, three_dots_str, Control::Color::Dark,
	  valve_program_selector);
}

/*****************************************************************************/

void enableSonoffValveGUI(bool enable) {

	ESPUI.updateLabel(valve_info_label, three_dots_str);

	ESPUI.updateSelect(valve_program_selector, -1);
	ESPUI.updateNumber(valve_cycles_number, 0);
	ESPUI.updateNumber(valve_worktime_number, 0);
	ESPUI.updateNumber(valve_volume_number, 0);
	ESPUI.updateNumber(valve_pause_number, 0);

	enableControlStyle(valve_program_selector, enable);
	enableControlStyle(valve_cycles_number, enable);
	enableControlStyle(valve_worktime_number, enable);
	enableControlStyle(valve_volume_number, enable);
	enableControlStyle(valve_pause_number, enable);
	enableControlStyle(save_program_button, enable);
	enableControlStyle(load_program_button, enable);
	enableControlStyle(start_program_button, enable);
	enableControlStyle(stop_program_button, enable);
	enableControlStyle(send_program_button, enable);
	enableControlStyle(send_program_2_button, enable);
	enableControlStyle(valve_info_label, enable);
}

/*****************************************************************************/

uint16_t dual_valve_gui_base_id;

#define DV_CHANNEL_SELECTOR (dual_valve_gui_base_id + 0)
#define DV_PROGRAM_SELECTOR (dual_valve_gui_base_id + 1)
#define DV_TOTAL_DURATION (dual_valve_gui_base_id + 2)       //+label
#define DV_IRRIGATION_DURATION (dual_valve_gui_base_id + 4)  //+label
#define DV_PAUSE_TIME (dual_valve_gui_base_id + 6)           //+label
#define DV_FAILSAFE_TIME (dual_valve_gui_base_id + 8)        //+label
#define DV_VOLUME (dual_valve_gui_base_id + 10)              //+label
#define DV_SAVE_BUTTON (dual_valve_gui_base_id + 12)
#define DV_LOAD_BUTTON (dual_valve_gui_base_id + 13)
#define DV_START_BUTTON (dual_valve_gui_base_id + 14)
#define DV_STOP_BUTTON (dual_valve_gui_base_id + 15)
#define DV_SEND_BUTTON (dual_valve_gui_base_id + 16)
#define DV_SEND2_BUTTON (dual_valve_gui_base_id + 17)
#define DV_INFO_LABEL (dual_valve_gui_base_id + 18)

template<typename... Args>
void addGUIObject(uint16_t check_id, Args &&...args) {

	uint16_t id = ESPUI.addControl(std::forward<Args>(args)...);
	if (check_id != id)
		log_e("GUI ID CREATION FATAL ERROR ID MISMATCH %u vs %u", check_id, id);
}

/*const char *gui_mismatch_str = "GUI ID CREATION FATAL ERROR ID MISMATCH";

#define addGUIObject(id,...) \
if (id != ESPUI.addControl(__VA_ARGS__)) \
log_e("%s %u", gui_mismatch_str, id)*/

void buildSonoffDualValveGUI(uint16_t advanced_devices_tab) {

	dual_valve_gui_base_id = ESPUI.addControl(
	  Control::Type::Select, "SONOFF SWV-ZF2 VALVE", (long)-1,
	  Control::Color::Dark, advanced_devices_tab, generalCallback);

	addGUIObject(
	  DV_PROGRAM_SELECTOR, Control::Type::Select, "SONOFF SWV-ZF2 VALVE",
	  (long)-1, Control::Color::Dark, dual_valve_gui_base_id,
	  generalCallback);

	addGUIObject(
	  DV_TOTAL_DURATION, Control::Type::Number, empty_str, (long)0,
	  Control::Color::Dark, dual_valve_gui_base_id, generalMinMaxCallback,
	  (void *)719);

	addClearLabel(
	  "Total duration time (1 - 719 min)", dual_valve_gui_base_id);

	addGUIObject(
	  DV_IRRIGATION_DURATION, Control::Type::Number, empty_str, (long)0,
	  Control::Color::Dark, dual_valve_gui_base_id, generalMinMaxCallback,
	  (void *)719);

	addClearLabel(
	  "Irrigation duration time (1 - 719 min)", dual_valve_gui_base_id);

	addGUIObject(
	  DV_PAUSE_TIME, Control::Type::Number, empty_str, (long)0,
	  Control::Color::Dark, dual_valve_gui_base_id, generalMinMaxCallback,
	  (void *)719);

	addClearLabel(
	  "Irrigation pause time (1 - 719 min)", dual_valve_gui_base_id);

	addGUIObject(
	  DV_FAILSAFE_TIME, Control::Type::Number, empty_str, (long)0,
	  Control::Color::Dark, dual_valve_gui_base_id, generalMinMaxCallback,
	  (void *)719);

	addClearLabel(
	  "Failsafe time (0 - 719 min)", dual_valve_gui_base_id);

	addGUIObject(
	  DV_VOLUME, Control::Type::Number, empty_str, (long)0,
	  Control::Color::Dark, dual_valve_gui_base_id, generalMinMaxCallback,
	  (void *)10000);

	addClearLabel(
	  "Valve cycle volume (0 L - 10 000 L)", dual_valve_gui_base_id);

	addGUIObject(
	  DV_SAVE_BUTTON, Control::Type::Button, empty_str, "Save program",
	  Control::Color::Dark, dual_valve_gui_base_id, valveCallback,
	  (void *)GUI_CB_SAVE_PROGRAM_FLAG);

	addGUIObject(
	  DV_LOAD_BUTTON, Control::Type::Button, empty_str, "Load program",
	  Control::Color::Dark, dual_valve_gui_base_id, valveCallback,
	  (void *)GUI_CB_LOAD_PROGRAM_FLAG);

	addGUIObject(
	  DV_START_BUTTON, Control::Type::Button, empty_str, "Start program",
	  Control::Color::Dark, dual_valve_gui_base_id, valveCallback,
	  (void *)GUI_CB_START_PROGRAM_FLAG);

	addGUIObject(
	  DV_STOP_BUTTON, Control::Type::Button, empty_str, "Stop program",
	  Control::Color::Dark, dual_valve_gui_base_id, valveCallback,
	  (void *)GUI_CB_STOP_PROGRAM_FLAG);

	addGUIObject(
	  DV_SEND_BUTTON, Control::Type::Button, empty_str,
	  "Save program in Supla channel (#1)", Control::Color::Dark,
	  dual_valve_gui_base_id, valveCallback, (void *)GUI_CB_SEND_PROGRAM_FLAG);

	addGUIObject(
	  DV_SEND2_BUTTON, Control::Type::Button, empty_str,
	  "Save program in Supla channel (#2)", Control::Color::Dark,
	  dual_valve_gui_base_id, valveCallback, (void *)GUI_CB_SEND_PROGRAM_2_FLAG);

	addGUIObject(
	  DV_INFO_LABEL, Control::Type::Label, empty_str, three_dots_str,
	  Control::Color::Dark, dual_valve_gui_base_id);

	ESPUI.addControl(
	  Control::Type::Option, "Select valve channel...", (long)-1,
	  Control::Color::None, DV_CHANNEL_SELECTOR);

	ESPUI.addControl(
	  Control::Type::Option, "Channel A", (long)1, Control::Color::None,
	  DV_CHANNEL_SELECTOR);

	ESPUI.addControl(
	  Control::Type::Option, "Channel B", (long)2, Control::Color::None,
	  DV_CHANNEL_SELECTOR);

	ESPUI.addControl(
	  Control::Type::Option, "Select program...", (long)-1,
	  Control::Color::None, DV_PROGRAM_SELECTOR);

	ESPUI.addControl(
	  Control::Type::Option, "Time program...", (long)0, Control::Color::None,
	  DV_PROGRAM_SELECTOR);

	ESPUI.addControl(
	  Control::Type::Option, "Volume program...", (long)1, Control::Color::None,
	  DV_PROGRAM_SELECTOR);

	ESPUI.addControl(
	  Control::Type::Option, "Time + Interval program...", (long)2,
	  Control::Color::None, DV_PROGRAM_SELECTOR);
}

/*****************************************************************************/

void enableSonoffDualValveGUI(bool enable) {

	ESPUI.updateLabel(DV_INFO_LABEL, three_dots_str);

	ESPUI.updateSelect(DV_CHANNEL_SELECTOR, -1);
	ESPUI.updateSelect(DV_PROGRAM_SELECTOR, -1);
	ESPUI.updateNumber(DV_TOTAL_DURATION, 0);
	ESPUI.updateNumber(DV_IRRIGATION_DURATION, 0);
	ESPUI.updateNumber(DV_VOLUME, 0);
	ESPUI.updateNumber(DV_PAUSE_TIME, 0);
	ESPUI.updateNumber(DV_FAILSAFE_TIME, 0);

	enableControlStyle(DV_CHANNEL_SELECTOR, enable);
	enableControlStyle(DV_PROGRAM_SELECTOR, enable);
	enableControlStyle(DV_TOTAL_DURATION, enable);
	enableControlStyle(DV_IRRIGATION_DURATION, enable);
	enableControlStyle(DV_FAILSAFE_TIME, enable);
	enableControlStyle(DV_VOLUME, enable);
	enableControlStyle(DV_PAUSE_TIME, enable);
	enableControlStyle(DV_SAVE_BUTTON, enable);
	enableControlStyle(DV_LOAD_BUTTON, enable);
	enableControlStyle(DV_START_BUTTON, enable);
	enableControlStyle(DV_STOP_BUTTON, enable);
	enableControlStyle(DV_SEND_BUTTON, enable);
	enableControlStyle(DV_SEND2_BUTTON, enable);
	enableControlStyle(DV_INFO_LABEL, enable);
}

/*****************************************************************************/

void enableTuyaGasDetectorGUI(bool enable) {

	ESPUI.updateSelect(gas_alarm_ringtone_selector, -1);
	ESPUI.updateNumber(gas_alarm_time_number, 0);

	ESPUI.updateLabel(gas_alarm_info_label, three_dots_str);
	updateLabel_C(gas_alarm_Tuya_payload_label, three_dots_str);

	enableControlStyle(gas_alarm_ringtone_selector, enable);
	enableControlStyle(gas_alarm_time_number, enable);
	enableControlStyle(gas_alarm_ringtone_button, enable);
	enableControlStyle(gas_alarm_time_button, enable);
	enableControlStyle(gas_alarm_self_test_button, enable);
	enableControlStyle(gas_alarm_silence_button, enable);
}

/*****************************************************************************/

void buildTuyaGasDetectorGUI(uint16_t advanced_devices_tab) {

	static const char ringtones[][9] PROGMEM = {
		"MELODY 1", "MELODY 2", "MELODY 3", "MELODY 4", "MELODY 5"
	};

	gas_alarm_ringtone_selector = ESPUI.addControl(
	  Control::Type::Select, "GAS DETECTOR", (long int)-1,
	  Control::Color::Dark, advanced_devices_tab, generalCallback);

	ESPUI.addControl(
	  Control::Type::Option, "Select alarm ringtone...", (long int)-1,
	  Control::Color::None, gas_alarm_ringtone_selector);

	for (uint8_t r = 0; r < 5; r++) {

		ESPUI.addControl(
		  Control::Type::Option, ringtones[r], r,
		  Control::Color::None, gas_alarm_ringtone_selector);
	}

	ESPUI.addControl(
	  Control::Type::Separator, empty_str, empty_str,
	  Control::Color::None, gas_alarm_ringtone_selector);

	gas_alarm_time_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0,
	  Control::Color::Dark, gas_alarm_ringtone_selector,
	  generalMinMaxCallback, (void *)180);

	addClearLabel(
	  "Alarm duration (0-180 s)", gas_alarm_ringtone_selector);

	gas_alarm_ringtone_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Send alarm ringtone",
	  Control::Color::Dark, gas_alarm_ringtone_selector, valveCallback,
	  (void *)GUI_CB_SEND_RINGTONE_FLAG);

	gas_alarm_time_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Send alarm duration",
	  Control::Color::Dark, gas_alarm_ringtone_selector,
	  valveCallback, (void *)GUI_CB_SEND_TIME_FLAG);

	gas_alarm_self_test_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Self test",
	  Control::Color::Dark, gas_alarm_ringtone_selector, valveCallback,
	  (void *)GUI_CB_SELF_TEST_FLAG);

	gas_alarm_silence_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Silence alarm",
	  Control::Color::Dark, gas_alarm_ringtone_selector, valveCallback,
	  (void *)GUI_CB_SILENCE_FLAG);

	//working_str = three_dots_str;
	gas_alarm_info_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, three_dots_str,
	  Control::Color::Dark, gas_alarm_ringtone_selector);

	gas_alarm_Tuya_payload_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, working_str,
	  Control::Color::Dark, gas_alarm_ringtone_selector);
}

/*****************************************************************************/

void enableMoesAlarmGUI(bool enable) {

	ESPUI.updateSelect(moes_alarm_melody_selector, -1);
	ESPUI.updateNumber(moes_alarm_duration_number, 0);
	ESPUI.updateNumber(moes_alarm_volume_number, 0);

	ESPUI.updateLabel(moes_alarm_info_label, three_dots_str);
	updateLabel_C(moes_alarm_Tuya_payload_label, three_dots_str);

	enableControlStyle(moes_alarm_melody_selector, enable);
	enableControlStyle(moes_alarm_duration_number, enable);
	enableControlStyle(moes_alarm_volume_number, enable);
	enableControlStyle(moes_alarm_melody_button, enable);
	enableControlStyle(moes_alarm_duration_button, enable);
	enableControlStyle(moes_alarm_volume_button, enable);
}

/*****************************************************************************/

void buildMoesAlarmGUI(uint16_t advanced_devices_tab) {

	static const char melodies[][10] PROGMEM = {
		"MELODY 1", "MELODY 2", "MELODY 3", "MELODY 4", "MELODY 5", "MELODY 6",
		"MELODY 7", "MELODY 8", "MELODY 9", "MELODY 10", "MELODY 11", "MELODY 12",
		"MELODY 13", "MELODY 14", "MELODY 15", "MELODY 16", "MELODY 17",
		"MELODY 18"
	};

	moes_alarm_melody_selector = ESPUI.addControl(
	  Control::Type::Select, "SIREN ALARM", (long int)-1,
	  Control::Color::Dark, advanced_devices_tab, generalCallback);

	ESPUI.addControl(
	  Control::Type::Option, "Select alarm melody...", (long int)-1,
	  Control::Color::None, moes_alarm_melody_selector);

	for (uint8_t m = 0; m < 18; m++) {

		ESPUI.addControl(
		  Control::Type::Option, melodies[m], m, Control::Color::None,
		  moes_alarm_melody_selector);
	}

	ESPUI.addControl(
	  Control::Type::Separator, empty_str, empty_str, Control::Color::None,
	  moes_alarm_melody_selector);

	moes_alarm_duration_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0,
	  Control::Color::Dark, moes_alarm_melody_selector,
	  generalMinMaxCallback, (void *)1800);

	addClearLabel(
	  "Alarm duration (0 - 1800 s)", moes_alarm_melody_selector);

	moes_alarm_volume_number = ESPUI.addControl(
	  Control::Type::Number, empty_str, (long int)0,
	  Control::Color::Dark, moes_alarm_melody_selector,
	  generalMinMaxCallback, (void *)2);

	addClearLabel(
	  "Alarm volume (0 - 2)", moes_alarm_melody_selector);

	moes_alarm_melody_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Send alarm melody",
	  Control::Color::Dark, moes_alarm_melody_selector, valveCallback,
	  (void *)GUI_CB_SEND_MELODY_FLAG);

	moes_alarm_duration_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Send alarm duration",
	  Control::Color::Dark, moes_alarm_melody_selector, valveCallback,
	  (void *)GUI_CB_SEND_DURATION_FLAG);

	moes_alarm_volume_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "Send alarm volume",
	  Control::Color::Dark, moes_alarm_melody_selector, valveCallback,
	  (void *)GUI_CB_SEND_VOLUME_FLAG);

	//working_str = three_dots_str;
	moes_alarm_info_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, three_dots_str,
	  Control::Color::Dark, moes_alarm_melody_selector);

	moes_alarm_Tuya_payload_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, working_str,
	  Control::Color::Dark, moes_alarm_melody_selector);
}

/*****************************************************************************/

void enableTuyaDevicesControls(bool enable) {

	if (enable == bool(controls_enabled_flags & TUYA_DEVICES_ENABLED_FLAG))
  return;

	updateLabel_C(
	  Tuya_devices_tab_controls_table[Tuya_device_info_label], three_dots_str);

	for (uint16_t i = Tuya_datapoint_id_selector;
	     i < Tuya_device_last_enum_position; i++)

		enableControlStyle(Tuya_devices_tab_controls_table[i], enable);

	enable ? controls_enabled_flags |= TUYA_DEVICES_ENABLED_FLAG : controls_enabled_flags &= ~TUYA_DEVICES_ENABLED_FLAG;
}

/*****************************************************************************/

void rebuildTuyaDevicesDatapointsList(uint8_t Tuya_device_slot) {

	ESPUI.updateControlValue(
	  Tuya_devices_tab_controls_table[Tuya_datapoint_id_selector], -1);
}

/*****************************************************************************/

void buildTuyaCustomClusterTabGUI() {

	auto Tuya_custom_cluster_tab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, "Tuya custom cluster (0xEF00) devices",
	  Control::Color::Dark, Control::noParent);

	Tuya_devices_tab_controls_table[Tuya_device_selector] =
	  ESPUI.addControl(
	    Control::Type::Select, "TCC ZigBee devices", (long int)-1,
	    Control::Color::Dark, Tuya_custom_cluster_tab,
	    TuyaDeviceSelectorCallback);

	working_str = three_dots_str;
	Tuya_devices_tab_controls_table[Tuya_device_info_label] = ESPUI.addControl(
	  Control::Type::Label, "TCC ZigBee device", working_str,
	  Control::Color::Dark, Tuya_custom_cluster_tab);

	auto main_panel = ESPUI.addControl(
    Control::Type::Label, "Tuya custom cluster panel", empty_str,
		Control::Color::Dark, Tuya_custom_cluster_tab);
  
  ESPUI.setPanelWide(main_panel, true);
  ESPUI.setElementStyle(main_panel, clearLabelStyle);

  Tuya_devices_tab_controls_table[Tuya_datapoint_id_selector] =
	ESPUI.addControl(
      Control::Type::Select, "TCC ZigBee device datapoints", (long int)-1,
      Control::Color::Dark, main_panel, TuyaDatapointIdSelectorCallback);

  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_datapoint_id_selector],
    "width: calc(25% - 10px); min-width: 160px; margin: 0 5px 10px 5px;");

  Tuya_devices_tab_controls_table[Tuya_datapoint_id_number] =
    ESPUI.addControl(
      Control::Type::Number, "DP ID (1-255)", (long int)0, Control::Color::Dark,
      main_panel, generalMinMaxCallback, (void *)255);

  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_datapoint_id_number],
    "width: calc(12% - 10px); min-width: 90px; margin: 0 5px 10px 5px;");

  Tuya_devices_tab_controls_table[Tuya_datapoint_type_selector] =
    ESPUI.addControl(
      Control::Type::Select, "Tuya datapoint type", (long int)-1,
      Control::Color::Dark, main_panel, TuyaDatapointTypeSelectorCallback);

  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_datapoint_type_selector],
    "width: calc(25% - 10px); min-width: 160px; margin: 0 5px 10px 5px;");

  Tuya_devices_tab_controls_table[Tuya_datapoint_length_number] =
    ESPUI.addControl(
      Control::Type::Number, "Length (1-58)", (long int)0, Control::Color::Dark,
      main_panel, generalMinMaxCallback, (void *)58);

  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_datapoint_length_number],
    "width: calc(13% - 10px); min-width: 90px; margin: 0 5px 10px 5px;");

  Tuya_devices_tab_controls_table[Tuya_datapoint_value_number] =
    ESPUI.addControl(
      Control::Type::Number, "Value (no range check)", (long int)0, 
      Control::Color::Dark, main_panel, generalCallback);

  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_datapoint_value_number],
    "width: calc(25% - 10px); min-width: 160px; margin: 0 5px 10px 5px;");

  ESPUI.addControl(
    Control::Type::Option, "Select Tuya datapoint type...", (long int)-1,
    Control::Color::None,
    Tuya_devices_tab_controls_table[Tuya_datapoint_type_selector]);

  for (uint8_t t = 0; t < 6; t++) {
    
    ESPUI.addControl(
      Control::Type::Option, Tuya_datapoint_types[t].Tuya_datapoint_type_name,
      Tuya_datapoint_types[t].Tuya_datapoint_type_id, Control::Color::None,
      Tuya_devices_tab_controls_table[Tuya_datapoint_type_selector]);
  }

	working_str = three_dots_str;
	Tuya_devices_tab_controls_table[Tuya_datapoint_description_label] =
	  ESPUI.addControl(
	    Control::Type::Label, "Datapoint description", working_str, 
			Control::Color::Dark, main_panel);

	/*addClearLabel(
	  "Datapoint acceptable values description.<br>"
	  "Use it to fill datapoint value field.", main_panel);*/

	ESPUI.setElementStyle(
	  Tuya_devices_tab_controls_table[Tuya_datapoint_description_label],
	  "text-align: left; font-family:tahoma; font-size: "
	  "4 px; font-style: normal; font-weight: normal;");

  Tuya_devices_tab_controls_table[Tuya_device_data_request_button] =
    ESPUI.addControl(
      Control::Type::Button, empty_str, "Data request",
      Control::Color::Dark, main_panel, TuyaCustomCmdCallback, 
      (void *)GUI_CB_SEND_TUYA_REQUEST_FLAG);

  Tuya_devices_tab_controls_table[Tuya_device_data_query_button] =
    ESPUI.addControl(
      Control::Type::Button, empty_str, "Data query",
      Control::Color::Dark, main_panel, TuyaCustomCmdCallback, 
      (void *)GUI_CB_SEND_TUYA_QUERY_FLAG);

  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_device_data_request_button],
    "width: calc(45% - 15px); min-width: 130px; margin: 0 15px 10px 5px;");
    
  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_device_data_query_button],
    "width: calc(45% - 15px); min-width: 130px; margin: 0 5px 10px 15px;");

  working_str = three_dots_str;
  
  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label] =
    ESPUI.addControl(
      Control::Type::Label, "Command Result", working_str,
      Control::Color::Dark, main_panel);

  Tuya_devices_tab_controls_table[Tuya_device_payload_label] =
    ESPUI.addControl(
      Control::Type::Label, "Command Response payload", working_str,
      Control::Color::Dark, main_panel);

  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
    "width: calc(50% - 10px); min-width: 200px; margin: 0 5px 10px 5px;");
    
  ESPUI.setElementStyle(
    Tuya_devices_tab_controls_table[Tuya_device_payload_label],
    "width: calc(50% - 10px); min-width: 200px; margin: 0 5px 10px 5px; ");
}

/*****************************************************************************/

void buildAdvancedDevicesTabGUI() {

	auto advanced_devices_tab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, "Advanced devices", Control::Color::Dark,
	  Control::noParent);

	advanced_device_selector = ESPUI.addControl(
	  Control::Type::Select, "Advanced ZigBee devices", (long int)-1,
	  Control::Color::Dark, advanced_devices_tab,
	  advancedDeviceSelectorCallback);

	for (Z2S_Device *device : Z2S_Devices) {

    if (device->isAdvancedDevice()) {

      switch (device->getDeviceDescId()) {

        case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE:
          isSonoffValvePresent = true;
          break;

        case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE:
          isSonoffDualValvePresent = true;
          break;

        case Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR:
          isTuyaGasDetectorPresent = true;
          break;

        case Z2S_DEVICE_DESC_MOES_ALARM:
          isMoesAlarmPresent = true;
          break;
      }
    }
  }
	working_str = three_dots_str;
	advanced_device_info_label = ESPUI.addControl(
	  Control::Type::Label, "Advanced ZigBee device", working_str,
	  Control::Color::Dark, advanced_devices_tab);
	// Filled from a 512 B buffer.
	ESPUI.reserveValue(advanced_device_info_label, 511);

	//SONOFF VALVE SWV
	if (Z2S_Device::hasZbDevice(Z2S_DEVICE_DESC_SONOFF_SMART_VALVE)) {

		buildSonoffValveGUI(advanced_devices_tab);
		enableSonoffValveGUI(false);
	}

	//SONOFF VALVE SWV-ZF2
	if (Z2S_Device::hasZbDevice(Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE)) {

		buildSonoffDualValveGUI(advanced_devices_tab);
		enableSonoffDualValveGUI(false);
	}

	//GAS DETECTOR
	if (Z2S_Device::hasZbDevice(Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR)) {

		buildTuyaGasDetectorGUI(advanced_devices_tab);
		enableTuyaGasDetectorGUI(false);
	}
	//MOES ALARM
	if (Z2S_Device::hasZbDevice(Z2S_DEVICE_DESC_MOES_ALARM)) {

		buildMoesAlarmGUI(advanced_devices_tab);
		enableMoesAlarmGUI(false);
	}
}

/*****************************************************************************/

const char *getSuplaActionName(Supla::Action action_id) {

	uint16_t actions_number = sizeof(Supla_actions) / sizeof(Supla_action_type_t);

	for (uint16_t i = 0; i < actions_number; i++)
		if (Supla_actions[i].Supla_action_id == action_id)
			return Supla_actions[i].Supla_action_name;
	return "Unknown";
}

/*****************************************************************************/

const char *getSuplaEventName(Supla::Event event_id, bool is_condition) {

	uint16_t events_number = sizeof(Supla_events) / sizeof(Supla_event_type_t);

	for (uint16_t i = 0; i < events_number; i++)

		if ((Supla_events[i].Supla_event_id == event_id) && 
				(Supla_events[i].is_condition == is_condition))
			return Supla_events[i].Supla_event_name;
	return "Unknown";
}

	/*****************************************************************************/

	void sprintfAction(z2s_channel_action_t &action) {

		char general_purpose_gui_buffer[512] = {};

		if (action.is_condition)
			snprintf(
				general_purpose_gui_buffer, 512,
				"<b>Action#:</b> <i>%d</i> <b>of</b> <i>%d</i><br><br>"
				"<b>Action name:</b> <i>%s (%s)</i><br><br>"
				"<b>Condition:</b> <i>{%s}</i><br>"
				"with <b>value(s) = </b> <i>%.2f, %.2f </i><br>"
				"<b>for source channel:</b> <i>[%s]</i><br><br>"
				"<b>Action:</b> <i>{%s}</i> <b><br>"
				"on destination channel:</b> <i>[%s]</i> (subaction id %u::%lu)",
				current_action_counter, Z2S_getActionsNumber(), action.action_name,
				action.is_enabled ? "enabled" : "disabled",
				getSuplaEventName(action.src_Supla_event, action.is_condition),
				action.min_value, action.max_value,
				Z2S_Core::getZ2SChannelNameByChannelNumber(action.src_Supla_channel),
				getSuplaActionName(action.dst_Supla_action),
				Z2S_Core::getZ2SChannelNameByChannelNumber(action.dst_Supla_channel),
				action.subaction_id, action.reserved32);
		else
			snprintf(
				general_purpose_gui_buffer, 512,
				"<b>Action#:</b> <i>%d</i> <b>of</b> <i>%d</i><br><br>"
				"<b>Action name:</b> <i>%s (%s)</i><br><br>"
				"<b>Event:</b> <i>{%s}</i><br>"
				"<b>from source channel:</b> <i>[%s]</i><br><br>"
				"<b>Action:</b> <i>{%s}</i> <b><br>"
				"on destination channel:</b> <i>[%s]</i> (subaction id %u::%lu)",
				current_action_counter, Z2S_getActionsNumber(), action.action_name,
				action.is_enabled ? "enabled" : "disabled", getSuplaEventName(
					action.src_Supla_event, action.is_condition),
				Z2S_Core::getZ2SChannelNameByChannelNumber(action.src_Supla_channel),
				getSuplaActionName(action.dst_Supla_action),
				Z2S_Core::getZ2SChannelNameByChannelNumber(action.dst_Supla_channel),
				action.subaction_id, action.reserved32);

		working_str = general_purpose_gui_buffer;
	}

/*****************************************************************************/

void enableActionDetails(bool enable) {

	if (!enable) {

		ESPUI.updateSwitcher(action_enabled_switcher, false);
		ESPUI.updateText(action_name_text, "");
		ESPUI.updateText(action_description_text, working_str);
		ESPUI.updateSelect(action_source_channel_selector, -1);
		ESPUI.updateSelect(action_event_selector, -1);
		ESPUI.updateSelect(action_destination_channel_selector, -1);
		ESPUI.updateSelect(action_action_selector, -1);
		ESPUI.updateNumber(action_subaction_number, 0);
		ESPUI.updateText(action_condition_threshold_1_number, "0.00");
		ESPUI.updateText(action_condition_threshold_2_number, working_str);
	}

	enableControlStyle(action_details_label, enable);
	enableControlStyle(action_enabled_switcher, enable);
	enableControlStyle(action_name_text, enable);
	enableControlStyle(action_description_text, enable);
	enableControlStyle(action_source_channel_selector, enable);
	enableControlStyle(action_event_selector, enable);
	enableControlStyle(action_destination_channel_selector, enable);
	enableControlStyle(action_action_selector, enable);
	enableControlStyle(action_subaction_number, enable);
	enableControlStyle(action_condition_threshold_1_number, enable);
	enableControlStyle(action_condition_threshold_2_number, enable);
	if (enable)
		actionSelectorCallback(nullptr, -1, nullptr);
}

void enableActionControls(bool enable) {

	//enableControlStyle(table_first_button, enable);
	//enableControlStyle(table_next_button, enable);
	//enableControlStyle(table_prev_button, enable);
	//enableControlStyle(table_last_button, enable);
}

/*****************************************************************************/

void updateActionButtons() {

  bool has_selected_action = (current_action_id >= 0);
  bool is_viewing = (current_action_gui_state == VIEW_ACTION);

  enableControlStyle(action_new_button, is_viewing);
  enableControlStyle(action_edit_button, is_viewing && has_selected_action);
  enableControlStyle(action_copy_button, is_viewing && has_selected_action);
  enableControlStyle(action_chain_button, is_viewing && has_selected_action);
  enableControlStyle(action_remove_button, is_viewing && has_selected_action);

  enableControlStyle(action_save_button, !is_viewing);
  enableControlStyle(action_cancel_button, !is_viewing);
}

/*void updateActionButtons() {

	bool action_save_button_enable;
	bool action_new_button_enable;
	bool action_edit_button_enable;
	bool action_copy_button_enable;
	bool action_cancel_button_enable;
	bool action_remove_button_enable;

	switch (current_action_gui_state) {


		case VIEW_ACTION:
			{

				action_save_button_enable = false;
				action_cancel_button_enable = false;

				if (current_action_id == -1) {

					action_edit_button_enable = false;
					action_remove_button_enable = false;
					action_copy_button_enable = false;
				} else {

					action_edit_button_enable = true;
					action_remove_button_enable = true;
					action_copy_button_enable = true;
				}

				action_new_button_enable = true;
			}
			break;


		case NEW_ACTION:
			{

				action_save_button_enable = true;
				action_new_button_enable = false;
				action_edit_button_enable = false;
				action_cancel_button_enable = true;
				action_remove_button_enable = false;
			}
			break;


		case EDIT_ACTION:
			{

				action_save_button_enable = true;
				action_new_button_enable = false;
				action_edit_button_enable = false;
				action_cancel_button_enable = true;
				action_remove_button_enable = false;
			}
			break;


		case COPY_ACTION:
			{

				action_save_button_enable = true;
				action_new_button_enable = false;
				action_edit_button_enable = false;
				action_cancel_button_enable = true;
				action_remove_button_enable = false;
			}
			break;
	}

	enableControlStyle(action_save_button, action_save_button_enable);
	enableControlStyle(action_new_button, action_new_button_enable);
	enableControlStyle(action_edit_button, action_edit_button_enable);
	enableControlStyle(action_cancel_button, action_cancel_button_enable);
	enableControlStyle(action_remove_button, action_remove_button_enable);
	enableControlStyle(action_copy_button, action_remove_button_enable);
	enableControlStyle(action_chain_button, action_remove_button_enable);
}*/

/*****************************************************************************/

void updateActionDetails(
  z2s_channel_action_t &action, bool empty_action = false) {

	if (current_action_gui_state == VIEW_ACTION) {

		if (previous_action_gui_state != VIEW_ACTION)
			enableActionDetails(false);
		return;
	}

	if (current_action_gui_state != VIEW_ACTION)
		enableActionControls(false);

	ESPUI.updateSwitcher(
		action_enabled_switcher, empty_action ? true : action.is_enabled);

	ESPUI.updateText(
		action_name_text, empty_action ? empty_str : 
			action.action_name);

	ESPUI.updateText(
		action_description_text, empty_action ? empty_str : 
		action.action_description);

	ESPUI.updateSelect(
	  action_source_channel_selector, empty_action ? -1 : 
		Z2S_Core::getZ2SChannelIndexByChannelNumber(action.src_Supla_channel));

	long action_id = empty_action ? -1 : action.is_condition ? 
		(0xFFFF + action.src_Supla_event) : action.src_Supla_event;
	ESPUI.updateSelect(action_event_selector, action_id);

	ESPUI.updateSelect(
	  action_destination_channel_selector, empty_action ? -1 : 
		Z2S_Core::getZ2SChannelIndexByChannelNumber(action.dst_Supla_channel));

	ESPUI.updateSelect(
	  action_action_selector, empty_action ? -1 : action.dst_Supla_action);

	actionSelectorCallback(
	  nullptr, empty_action ? -1 : action.dst_Supla_action, nullptr);

	ESPUI.updateNumber(
		action_subaction_number, empty_action ? 0 : action.subaction_id);

	char num_buf[16];
 	snprintf(
  	num_buf, sizeof(num_buf), "%.2f", empty_action ? 0.0 : action.min_value);
 	ESPUI.updateText(action_condition_threshold_1_number, num_buf);

 	snprintf(
  	num_buf, sizeof(num_buf), "%.2f", empty_action ? 0.0 : action.max_value);
 	ESPUI.updateText(action_condition_threshold_2_number, num_buf);
}

/*****************************************************************************/

bool fillActionDetails(z2s_channel_action_t &action) {

  action.is_enabled =
    ESPUI.getControl(action_enabled_switcher)->getValueInt();

  const char *action_name_str =
    ESPUI.getControl(action_name_text)->getValueCstr();
  size_t action_name_size =
    mbstrnlen(action_name_str, ACTION_NAME_MAX_SIZE - 1);
  memcpy(action.action_name, action_name_str, action_name_size);
  action.action_name[action_name_size] = '\0';

  const char *action_desc_str =
    ESPUI.getControl(action_description_text)->getValueCstr();
  size_t action_description_size =
    mbstrnlen(action_desc_str, ACTION_DESCRIPTION_MAX_SIZE - 1);
  memcpy(action.action_description, action_desc_str, action_description_size);
  action.action_description[action_description_size] = '\0';

  int32_t selector_value =
    ESPUI.getControl(action_source_channel_selector)->getValueInt();
  if (selector_value >= 0) {
    action.src_Supla_channel =
      Z2S_Core::getZ2SChannelNumberByChannelIndex(selector_value);
  } else {
    return false;
  }

  selector_value = ESPUI.getControl(action_event_selector)->getValueInt();
  if (selector_value >= 0) {
    if (selector_value >= 0xFFFF) {
      action.is_condition = true;
      action.src_Supla_event = (Supla::Event)(selector_value - 0xFFFF);
    } else {
      action.is_condition = false;
      action.src_Supla_event = (Supla::Event)selector_value;
    }
  } else {
    return false;
  }

  selector_value =
    ESPUI.getControl(action_destination_channel_selector)->getValueInt();
  if (selector_value >= 0) {
    action.dst_Supla_channel =
      Z2S_Core::getZ2SChannelNumberByChannelIndex(selector_value);
  } else {
    return false;
  }

  selector_value = ESPUI.getControl(action_action_selector)->getValueInt();
  if (selector_value >= 0) {
    action.dst_Supla_action = (Supla::Action)selector_value;
  } else {
    return false;
  }

  selector_value = ESPUI.getControl(action_subaction_number)->getValueInt();
  if (selector_value >= 0) {
    action.subaction_id = selector_value;
  } else {
    return false;
  }

  action.min_value = strtod(
    ESPUI.getControl(action_condition_threshold_1_number)->getValueCstr(),
    nullptr);

  action.max_value = strtod(
    ESPUI.getControl(action_condition_threshold_2_number)->getValueCstr(),
    nullptr);

  return true;
}

/*****************************************************************************/

uint16_t getSubactionsNumber(Supla::Action action_id) {

	uint16_t actions_number =
	  sizeof(Supla_actions) / sizeof(Supla_action_type_t);

	for (uint16_t i = 0; i < actions_number; i++)
		if (Supla_actions[i].Supla_action_id == action_id)
			return Supla_actions[i].max_subactions_number;
	return 0;
}

/*****************************************************************************/

void actionSelectorCallback(BasicControl *sender, int type, void *param) {

	int sender_value = type;

	if (sender)
		sender_value = sender->getValueInt();

	if ((sender_value < 0) || (sender_value >= UINT16_MAX)) {

		enableControlStyle(action_subaction_number, false);
		return;
	}

	uint16_t max_subactions_number =
	  getSubactionsNumber((Supla::Action)sender_value);

	if (max_subactions_number) {

		enableControlStyle(action_subaction_number, true);
		ESPUI.getControl(
		       action_subaction_number)
		  ->setUserData((void *)max_subactions_number);
	} 
	else {
		ESPUI.updateNumber(action_subaction_number, 0);
		enableControlStyle(action_subaction_number, false);
	}
}

/*****************************************************************************/

static const char *json_payload_begin_fmt =
  "{\"type\":\"EXEC_JS\",\"code\":\" ";

static const char *json_payload_end_fmt = " \"}";

static const char *update_select_start_fmt =
  "{\"type\":\"update_select\",\"clear\":%s,\"selected\":\"%ld\",\"targets\":[";

/*****************************************************************************/

static bool appendToBuffer(
  char *buf, size_t bufSize, size_t &offset, const char *format, ...) {

	if (offset >= bufSize) return false;

	va_list args;
	va_start(args, format);
	int32_t written = vsnprintf(buf + offset, bufSize - offset, format, args);
	va_end(args);

	if (written < 0 || (written >= (bufSize - offset)))
		return false;

	offset += written;
	return true;
}

/*****************************************************************************/

void buildActionsTableJsonHeader(
  char* buffer, size_t max_size, size_t& offset, uint16_t label_id, 
	int selected_index, bool append, int start_idx) {

  if (offset >= max_size) return;
  
  int len = snprintf(
    buffer + offset, max_size - offset, 
    "{\"type\":\"update_action_table\",\"target\":\"id%d\",\"s\":%d,"
    "\"append\":%s,\"start_idx\":%d,\"d\":[", 
    label_id, selected_index, append ? "true" : "false", start_idx);
  
  if (len > 0 && len < (max_size - offset)) offset += len;
}

/*****************************************************************************/

void addActionsTableJsonRow(
  char *buffer, size_t max_size, size_t &offset,
  z2s_channel_action_t &action, bool is_first) {

  if (offset >= max_size) return;

  appendToBuffer(buffer, max_size, offset, "%s[\"", is_first ? "" : ",");
  appendEscapedJsonString(buffer, max_size, offset, action.action_name);

  if (action.is_condition) {
    appendToBuffer(
      buffer, max_size, offset, " (%s)\",\"%s (v: %.2f, %.2f)\",\"",
      action.is_enabled ? "on" : "off",
      getSuplaEventName(action.src_Supla_event, action.is_condition),
      action.min_value, action.max_value);
  } else {
    appendToBuffer(
      buffer, max_size, offset, " (%s)\",\"%s\",\"",
      action.is_enabled ? "on" : "off",
      getSuplaEventName(action.src_Supla_event, action.is_condition));
  }

  appendEscapedJsonString(
    buffer, max_size, offset,
    Z2S_Core::getZ2SChannelNameByChannelNumber(action.src_Supla_channel));

  appendToBuffer(
    buffer, max_size, offset, "\",\"%s (sid: %u)\",\"",
    getSuplaActionName(action.dst_Supla_action), action.subaction_id);

  appendEscapedJsonString(
    buffer, max_size, offset,
    Z2S_Core::getZ2SChannelNameByChannelNumber(action.dst_Supla_channel));

  appendToBuffer(buffer, max_size, offset, "\"]");
}

/*****************************************************************************/

void buildActionsTableJsonFooter(
	char* buffer, size_t max_size, size_t& offset) {

  if (offset >= max_size) return;
  
  int len = snprintf(buffer + offset, max_size - offset, "]}");
  if (len > 0 && len < (max_size - offset)) offset += len;
}

/*****************************************************************************/

void buildActionsTableJsonPayload(
	uint16_t ui_label_id, int target_action_index) {
		
  Z2S_LOCAL_BUF(char, json_payload, 4096, 1024);
  const size_t MAX_JSON_SIZE = sizeof(json_payload);


  size_t offset = 0;

  int total_actions = Z2S_getActionsNumber();
  log_i("total actions %d", total_actions);

  if (total_actions == 0) {
    
		buildActionsTableJsonHeader(
      json_payload, MAX_JSON_SIZE, offset, ui_label_id, -1, false, 0);
    buildActionsTableJsonFooter(json_payload, MAX_JSON_SIZE, offset);
		sendWsTextAllThrottled(json_payload, offset);
    return;
  }

  int16_t next_action = Z2S_findNextActionPosition(0);
  Z2S_LOCAL_STRUCT(z2s_channel_action_t, new_action);
  bool is_first_in_batch = true;

  for (int i = 0; i < total_actions; i++) {
    if (is_first_in_batch) {
      offset = 0;
      bool is_appending = (i > 0);
      buildActionsTableJsonHeader(
        json_payload, MAX_JSON_SIZE, offset, ui_label_id, target_action_index, 
        is_appending, i);
    }

    Z2S_loadAction(next_action, new_action);

    addActionsTableJsonRow(
      json_payload, MAX_JSON_SIZE, offset, new_action, is_first_in_batch);
    is_first_in_batch = false;

    next_action = Z2S_findNextActionPosition(next_action + 1);

    if (((MAX_JSON_SIZE - offset) < 280) || (i == total_actions - 1)) {

      buildActionsTableJsonFooter(json_payload, MAX_JSON_SIZE, offset);

      log_i("Actions chunk size %u", (unsigned)offset);

      sendWsTextAllThrottled(json_payload, offset);
			is_first_in_batch = true;
    }
  }
}

/*****************************************************************************/


void sendActionsTableHighlight(uint16_t ui_label_id, int new_action_index) {
  
  char json_payload[128] = {};
  
  snprintf(
    json_payload, sizeof(json_payload), 
    "{\"type\":\"highlight_action_row\",\"target\":\"id%d\",\"s\":%d}", 
    ui_label_id, new_action_index);

  
  sendWsTextAllThrottled(json_payload, strlen(json_payload));
}

/*****************************************************************************/

void sendActionRowEdit(uint16_t ui_label_id, int target_action_index) {
  
	char json_payload[512] = {};
  size_t offset = 0;
  
  int len = snprintf(
    json_payload, sizeof(json_payload), 
    "{\"type\":\"edit_action_row\",\"target\":\"id%d\",\"idx\":%d,\"d\":", 
    ui_label_id, target_action_index);

  if (len > 0) offset += len;

	z2s_channel_action_t action {};

	//uint16_t action_position = Z2S_getActionPosition(target_action_index);
	Z2S_loadAction(current_action_id, action);

	//Z2S_loadAction(target_action_index, action);

  addActionsTableJsonRow(
		json_payload, sizeof(json_payload), offset, action, true);

  len = snprintf(json_payload + offset, sizeof(json_payload) - offset, "}");
  if (len > 0) offset += len;

	log_i("size %u, %s", strlen(json_payload), json_payload);

  sendWsTextAllThrottled(json_payload, strlen(json_payload));
}

/*****************************************************************************/
	
void enableActionsTable(bool enable) {

	char json_payload[256];

	snprintf(
		json_payload, sizeof(json_payload), 
		"{\"type\":\"EXEC_JS\",\"code\":\" setTableDisabled('id%u', %s); \"}", 
		actions_table_label_2, enable ? "false" : "true");

	log_i("size %u, %s", strlen(json_payload), json_payload);

	sendWsTextAllThrottled(json_payload, strlen(json_payload));
}

/*****************************************************************************/

void addIrCodesTableJsonRow(
  char *buffer, size_t max_size, size_t &offset, int16_t slot_id,
  z2s_ir_code_t &ir_code, bool is_first) {

  char preview_buf[68] = {};
  strncpy(preview_buf, ir_code.ir_code_base64, 60);
  if (strlen(ir_code.ir_code_base64) > 60) {
    strcat(preview_buf, "...");
  }

  appendToBuffer(
    buffer, max_size, offset,
    "%s[\"#%03d\",\"", is_first ? "" : ",", slot_id);
  appendEscapedJsonString(buffer, max_size, offset, ir_code.ir_code_name);
  appendToBuffer(buffer, max_size, offset, "\",\"");
  appendEscapedJsonString(buffer, max_size, offset, preview_buf);
  appendToBuffer(buffer, max_size, offset, "\"]");
}

/*****************************************************************************/

void buildIrCodesTableJsonPayload(
  uint16_t ui_label_id, int target_ir_code_index) {

  Z2S_LOCAL_BUF(char, json_payload, 4096, 1024);
  const size_t MAX_JSON_SIZE = sizeof(json_payload);
  
  size_t offset = 0;

  int total_codes = irCodesStorage.getCount();

  if (total_codes == 0) {
    current_ir_code_id = -1;
    current_ir_code_counter = -1;
    int len = snprintf(
      json_payload, MAX_JSON_SIZE,
      "{\"type\":\"update_action_table\",\"is_ir\":true,\"target\":\"id%d\","
      "\"s\":-1,\"append\":false,\"start_idx\":0,\"d\":[]}",
      ui_label_id);
    if (len > 0) {
      
			sendWsTextAllThrottled(json_payload, len);
    }
    return;
  }

  int16_t next_slot = irCodesStorage.findNext(0);
  Z2S_LOCAL_STRUCT(z2s_ir_code_t, ir_code);
  bool is_first_in_batch = true;

  for (int i = 0; i < total_codes; i++) {
    if (is_first_in_batch) {
      offset = 0;
      bool is_appending = (i > 0);
      appendToBuffer(
        json_payload, MAX_JSON_SIZE, offset,
        "{\"type\":\"update_action_table\",\"is_ir\":true,\"target\":\"id%d\","
        "\"s\":%d,\"append\":%s,\"start_idx\":%d,\"d\":[",
        ui_label_id, target_ir_code_index, is_appending ? "true" : "false", i);
    }

    irCodesStorage.load(next_slot, ir_code);

    addIrCodesTableJsonRow(
      json_payload, MAX_JSON_SIZE, offset, next_slot, ir_code, is_first_in_batch);
    is_first_in_batch = false;

    next_slot = irCodesStorage.findNext(next_slot + 1);

    if (((MAX_JSON_SIZE - offset) < 256) || (i == total_codes - 1)) {
      appendToBuffer(json_payload, MAX_JSON_SIZE, offset, "]}");
			sendWsTextAllThrottled(json_payload, offset);
      is_first_in_batch = true;
    }
  }
}

/*****************************************************************************/

void sendIrCodeRowEdit(uint16_t ui_label_id, int target_row_index) {

  char json_payload[512] = {};
  size_t offset = 0;

  appendToBuffer(
    json_payload, sizeof(json_payload), offset,
    "{\"type\":\"edit_action_row\",\"target\":\"id%d\",\"idx\":%d,\"d\":",
    ui_label_id, target_row_index);

  z2s_ir_code_t ir_code = {};
  irCodesStorage.load(current_ir_code_id, ir_code);

  addIrCodesTableJsonRow(
    json_payload, sizeof(json_payload), offset, current_ir_code_id, ir_code, 
		true);

  appendToBuffer(json_payload, sizeof(json_payload), offset, "}");
  sendWsTextAllThrottled(json_payload, strlen(json_payload));
}
/*****************************************************************************/

bool buildSelectJsonPreamble(
  char *json_payload, size_t json_payload_size, size_t &offset, bool clear,
  int32_t selected_value, uint8_t selectors_number,
  const uint16_t *selector_ids) {

	if (!appendToBuffer(json_payload, json_payload_size, offset,
	                    update_select_start_fmt, clear ? "true" : "false", selected_value)) {
		return false;
	}

	for (size_t i = 0; i < selectors_number; i++) {

		uint16_t select_index = selector_ids[i];

		if (select_index == 0xFFFF)
			continue;

		if (!appendToBuffer(json_payload, json_payload_size, offset,
		                    "\"select%u\",", select_index))
			return false;
	}

	offset--;

	if (!appendToBuffer(json_payload, json_payload_size, offset,
	                    "],\"options\":["))
		return false;

	return true;
}

/*****************************************************************************/

inline void extractSelectorIds(
  uint8_t count, va_list args, uint16_t *out_ids) {

	for (size_t i = 0; i < count; i++) {
		out_ids[i] = (uint16_t)va_arg(args, unsigned int);
	}
}

/*****************************************************************************/

static bool appendEscapedJsonString(
  char *buf, size_t bufSize, size_t &offset, const char *str) {

	if (!str) return true;

	while (*str) {

		if (offset + 2 >= bufSize) {

			return false;
		}

		if (*str == '"' || *str == '\\') {

			buf[offset++] = '\\';
			buf[offset++] = *str;
		} else if (*str == '\n') {

			buf[offset++] = '\\';
			buf[offset++] = 'n';
		} else if (*str == '\r') {

			buf[offset++] = '\\';
			buf[offset++] = 'r';
		} else if (*str == '\t') {

			buf[offset++] = '\\';
			buf[offset++] = 't';
		} else {
			buf[offset++] = *str;
		}
		str++;
	}

	buf[offset] = '\0';
	return true;
}

/*****************************************************************************/

template<typename YieldFunc>

bool buildSelectJsonPayloadGeneric(
  int32_t selected_value, uint8_t selectors_number,
  const uint16_t *selector_ids, const char *default_prompt,
  YieldFunc yield_options) {

  Z2S_LOCAL_BUF(char, json_payload, 4096, 1024);
  const size_t json_payload_size = sizeof(json_payload);
	size_t offset = 0;


	if (!buildSelectJsonPreamble(
	      json_payload, json_payload_size, offset, true, selected_value,
	      selectors_number, selector_ids)) {
		return false;
	}

	size_t options_added_number = 0;

	auto append_entry = [&](int32_t id, const char *name) -> bool {
		if ((json_payload_size - offset) < 128) {

			if (options_added_number > 0) offset--;

			if (!appendToBuffer(json_payload, json_payload_size, offset, "]}")) {
				return false;
			}

			log_i("size %u, %s", strlen(json_payload), json_payload);

			//sendWsTextAllThrottled(json_payload, strlen(json_payload));
			sendWsTextAllThrottled(json_payload, offset);

			options_added_number = 0;
			offset = 0;

			if (!buildSelectJsonPreamble(
			      json_payload, json_payload_size, offset, false, selected_value,
			      selectors_number, selector_ids)) {
				return false;
			}
		}

		if (!appendToBuffer(
		      json_payload, json_payload_size, offset, "[\"%ld\",\"", (long)id)) {
			return false;
		}

		if (!appendEscapedJsonString(
		      json_payload, json_payload_size, offset, name ? name : "")) {
			return false;
		}

		if (!appendToBuffer(
		      json_payload, json_payload_size, offset, "\"],")) {
			return false;
		}

		options_added_number++;
		return true;
	};

	if (default_prompt) {
		if (!append_entry(-1, default_prompt)) return false;
	}

	if (!yield_options(append_entry)) {
		return false;
	}

	if (options_added_number > 0) {
		offset--;

		if (!appendToBuffer(json_payload, json_payload_size, offset, "]}")) {
			return false;
		}

		log_i("size %u, %s", strlen(json_payload), json_payload);

		//sendWsTextAllThrottled(json_payload, strlen(json_payload));
		sendWsTextAllThrottled(json_payload, offset);
	}

	return true;
}

/*****************************************************************************/

bool buildChannelsSelectJsonPayload(
  bool switchbot_select, int32_t selected_value, uint8_t selectors_number,
  ...) {

	uint16_t selector_ids[selectors_number];
	va_list args;
	va_start(args, selectors_number);
	extractSelectorIds(selectors_number, args, selector_ids);
	va_end(args);

	const char *prompt = switchbot_select ? "Select SwitchBot channel..." : "Select Supla channel...";

	return buildSelectJsonPayloadGeneric(
	  selected_value, selectors_number, selector_ids, prompt,
	  [&](auto add_channel_option) {
		  for (auto *z2s_core : Z2S_Cores) {
			  if (!switchbot_select || z2s_core->isSwitchBot()) {

				  if (!add_channel_option(
				        z2s_core->getZ2SChannelIndex(), z2s_core->getZ2SChannelName()))
					  return false;
			  }
		  }

		  if (!switchbot_select) {
			  if (!add_channel_option(
			        GATEWAY_EVENTS_CHANNEL_INDEX, gateway_events_channel_name))
				  return false;
		  }

		  return true;
	  });
}

/*****************************************************************************/

enum ZbDeviceSelectType {
	ZB_DEVICE_SELECT_TYPE_ALL,
	ZB_DEVICE_SELECT_TYPE_AD,
	ZB_DEVICE_SELECT_TYPE_TCC,
	ZB_DEVICE_SELECT_TYPE_IR
};

/*****************************************************************************/

bool buildZbDevicesSelectJsonPayload(
  ZbDeviceSelectType select_type, int32_t selected_value,
  uint8_t selectors_number, ...) {

	uint16_t selector_ids[selectors_number];
	va_list args;
	va_start(args, selectors_number);
	extractSelectorIds(selectors_number, args, selector_ids);
	va_end(args);

		return buildSelectJsonPayloadGeneric(
			selected_value, selectors_number, selector_ids, "Select device...",
			[&](auto add_device_option) {
				
				for (Z2S_Device *device : Z2S_Devices) {

					if (device->getRecordId() && 
    					((select_type == ZB_DEVICE_SELECT_TYPE_ALL) || 
     					 (select_type == ZB_DEVICE_SELECT_TYPE_AD && 
							 	device->isAdvancedDevice()) ||
     					 (select_type == ZB_DEVICE_SELECT_TYPE_TCC && 
							 	device->hasTuyaCustomCluster()) ||
     					 (select_type == ZB_DEVICE_SELECT_TYPE_IR && 
							 	device->isIrRemote()))) {

						if (!add_device_option(device->getDeviceIndex(), 
									device->getDeviceLocalName())) return false;
					}
				}
				return true;
  	});
}

/*****************************************************************************/

bool buildEventsSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id, "Select source event...",
	  [&](auto add_event_option) {
		  for (const auto &evt : Supla_events) {

			  int event_id = evt.is_condition ? evt.Supla_event_id + 0xFFFF : 
					evt.Supla_event_id;

			  if (!add_event_option(event_id, evt.Supla_event_name)) return false;
		  }
		  return true;
	  });
}

/*****************************************************************************/

bool buildActionsSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {


	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,"Select destination action...", 
		[&](auto add_action_option) {
		  for (const auto &act : Supla_actions) {
			  if (!add_action_option(act.Supla_action_id, act.Supla_action_name))
				  return false;
		  }
		  return true;
	  });
}

/*****************************************************************************/

bool buildClustersSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,"Select ZigBee cluster...", 
		[&](auto add_cluster_option) {
		  for (const auto &zb_cluster : zigbee_clusters) {
			  if (!add_cluster_option(
			        zb_cluster.zigbee_cluster_id, zb_cluster.zigbee_cluster_name))
				  return false;
		  }
		  return true;
	  });
}

/*****************************************************************************/

bool buildAttributesSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id, "Select cluster attribute/command...", 
		[&](auto add_attribute_option) {
		  if (current_cluster_id == -1)
			  return true;

		  for (const auto &zb_attribute : zigbee_attributes) {

			  if (zb_attribute.zigbee_attribute_cluster_id == current_cluster_id) {

				  uint32_t attribute_position = &zb_attribute - zigbee_attributes;

				  if (!add_attribute_option(
				        attribute_position, zb_attribute.zigbee_attribute_name))
					  return false;
			  }
		  }
		  return true;
	  });
}

/*****************************************************************************/

bool buildTuyaDatapointsSelectJsonPayload(
  int32_t selected_value, uint8_t selectors_number, ...) {

	uint16_t selector_ids[selectors_number];
	va_list args;
	va_start(args, selectors_number);
	extractSelectorIds(selectors_number, args, selector_ids);
	va_end(args);

	return buildSelectJsonPayloadGeneric(
    selected_value, selectors_number, selector_ids,
    "Select predefined datapoint...", [&](auto add_Tuya_datapoint_option) {
      if (current_Tuya_device_id == -1)
        return true;

      Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(
				current_Tuya_device_id);

      if (!device)
        return true;

      uint32_t z2s_current_device_desc_id = device->getDeviceDescId();

      for (const auto &Tuya_datapoint : Tuya_datapoints) {

        if (Tuya_datapoint.z2s_device_desc_id == z2s_current_device_desc_id) {

          uint32_t datapoint_position = &Tuya_datapoint - Tuya_datapoints;
          if (!add_Tuya_datapoint_option(
                datapoint_position, Tuya_datapoint.Tuya_datapoint_name))
            return false;
        }
      }
      return true;
    });
}

/*****************************************************************************/

bool buildAttributeValuesSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {


	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,"Select attribute/command value...", 
		[&](auto add_value_option) {
		  if ((current_cluster_id == -1) || (current_attribute_idx == -1))
			  return true;

		  uint32_t current_attribute_id = zigbee_attributes[
					current_attribute_idx].zigbee_attribute_id;

		  for (const auto &zb_attribute_value : zigbee_attribute_values) {

			  if ((zb_attribute_value.zigbee_cluster_id == current_cluster_id) && 
						(zb_attribute_value.zigbee_attribute_id == 
							current_attribute_id)) {

				  uint32_t value_position = &zb_attribute_value - 
						zigbee_attribute_values;
				  if (!add_value_option(
				        value_position,
				        zb_attribute_value.zigbee_attribute_value_name))
					  return false;
			  }
		  }
		  return true;
	  });
}

/*****************************************************************************/

bool buildRemoteThermometerLocalFunctionsSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,
	  "Select connected local channel function...", [&](auto add_function_option) {
		  for (uint8_t ctf = 1; ctf < 4; ctf++) {

			  if (!add_function_option(
							ctf, CONNECTED_THERMOMETERS_FUNCTION_NAMES[ctf - 1]))
				  return false;
		  }
		  return true;
	  });
}
/*****************************************************************************/

#if Z2S_ENABLE_SUPLAN
bool buildSupLanRemoteSourceSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,
	  "Select the source...", [&](auto add_function_option) {
		  return add_function_option(
							Supla::Z2S_SupLanRemote::SOURCE_LAN, 
							"LAN: read") &&
						 add_function_option(
							Supla::Z2S_SupLanRemote::SOURCE_LAN_CONTROL,
							"LAN: read and control") &&
						 add_function_option(
							Supla::Z2S_SupLanRemote::SOURCE_LAN_BUTTON,
							"LAN: button events") &&
						 add_function_option(
							Supla::Z2S_SupLanRemote::SOURCE_SERVER, 
							"Server: read any channel");
	  });
}
/*****************************************************************************/
#endif

bool buildCalculatedThermometerLocalFunctionsSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,
	  "Select local channel function...", [&](auto add_function_option) {		
		  constexpr uint8_t funcs_count =
		    sizeof(calculated_thermomether_functions_names) /
		    sizeof(calculated_thermomether_functions_names[0]);

		  for (uint8_t ctf = 1; ctf <= funcs_count; ctf++) {

			  if (!add_function_option(
							ctf, calculated_thermomether_functions_names[ctf - 1]))
				  return false;
		  }
		  return true;
	  });
}

/*****************************************************************************/

void sortChannelsSelectors(int32_t selected_value) {

	addGUICommand(gui_cmd_sort_channels_selectors, selected_value);
}

/*****************************************************************************/

void sortChannelsSelectorsMain(int32_t select_value = -1) {

	if ((channel_selector < 0xFFFF) || 
			(action_source_channel_selector < 0xFFFF) || 
			(action_destination_channel_selector < 0xFFFF)) {

		buildChannelsSelectJsonPayload(
		  false, select_value, 3, channel_selector,
		  action_source_channel_selector, action_destination_channel_selector);

		if (channel_selector < 0xFFFF) {
			ESPUI.updateSelect(channel_selector, select_value);
			channelSelectorCallback(nullptr, select_value, nullptr);
		}
	}

	if (sb_channel_selector < 0xFFFF) {

		buildChannelsSelectJsonPayload(true, select_value, 1, sb_channel_selector);
		ESPUI.updateSelect(sb_channel_selector, select_value);
		sbChannelCallback(ESPUI.getControl(sb_channel_selector), SL_VALUE, nullptr);
	}
}

/*****************************************************************************/

void sortZbDevicesSelectors(int32_t selected_value) {

	addGUICommand(gui_cmd_sort_zbdevices_selectors, selected_value);
}

/*****************************************************************************/

void sortZbDevicesSelectorsMain(int32_t select_value = -1) {

	if ((device_selector < 0xFFFF) || 
			(clusters_attributes_table[clusters_attributes_device_selector] < 
				0xFFFF)) {

		buildZbDevicesSelectJsonPayload(
		  ZB_DEVICE_SELECT_TYPE_ALL, select_value, 2, device_selector,
		  clusters_attributes_table[clusters_attributes_device_selector]);

		if (device_selector < 0xFFFF) {
			ESPUI.updateSelect(device_selector, select_value);
			deviceSelectorCallback(nullptr, select_value, nullptr);
		}
	}

	if (advanced_device_selector < 0xFFFF) {

		buildZbDevicesSelectJsonPayload(
		  ZB_DEVICE_SELECT_TYPE_AD, select_value, 1, advanced_device_selector);
		ESPUI.updateSelect(advanced_device_selector, select_value);
		advancedDeviceSelectorCallback(nullptr, select_value, nullptr);
	}

	if (Tuya_devices_tab_controls_table[Tuya_device_selector] < 0xFFFF) {

		buildZbDevicesSelectJsonPayload(
		  ZB_DEVICE_SELECT_TYPE_TCC, select_value, 1,
		  Tuya_devices_tab_controls_table[Tuya_device_selector]);
		ESPUI.updateSelect(
			Tuya_devices_tab_controls_table[Tuya_device_selector], select_value);
		TuyaDeviceSelectorCallback(nullptr, select_value, nullptr);
	}

	if (ir_device_selector < 0xFFFF) {
		buildZbDevicesSelectJsonPayload(
		  ZB_DEVICE_SELECT_TYPE_IR, select_value, 1, ir_device_selector);
		ESPUI.updateSelect(ir_device_selector, select_value);
		irDeviceSelectorCallback(nullptr, select_value, nullptr);
	}
}

/*****************************************************************************/

void sortActionsEventsSelectorsMain(int32_t select_value = -1) {

	if (action_event_selector < 0xFFFF)
		buildEventsSelectJsonPayload(select_value, action_event_selector);

	if (action_action_selector < 0xFFFF)
		buildActionsSelectJsonPayload(select_value, action_action_selector);
}

/*****************************************************************************/

void sortClustersSelectorsMain(int32_t select_value = -1) {

	if (clusters_attributes_table[device_cluster_selector] < 0xFFFF)
		buildClustersSelectJsonPayload(
		  select_value, clusters_attributes_table[device_cluster_selector]);
}

/*****************************************************************************/

void sortAttributesSelectors() {

	addGUICommand(gui_cmd_sort_attributes_selectors);
}

/*****************************************************************************/

void sortAttributesSelectorsMain(int32_t select_value = -1) {

	if (clusters_attributes_table[device_attribute_id_selector] < 0xFFFF)
		buildAttributesSelectJsonPayload(
		  select_value,
		  clusters_attributes_table[device_attribute_id_selector]);
}

/*****************************************************************************/

void sortAttributeValuesSelectors() {


	addGUICommand(gui_cmd_sort_attribute_values_selectors);
}

/*****************************************************************************/

void sortAttributeValuesSelectorsMain(int32_t select_value = -1) {

	if (clusters_attributes_table[device_attribute_value_selector] < 0xFFFF)
		buildAttributeValuesSelectJsonPayload(
		  select_value,
		  clusters_attributes_table[device_attribute_value_selector]);
}

/*****************************************************************************/

void sortZbDevicesAndChannelsSelectors() {

	addGUICommand(gui_cmd_sort_zbdevices_and_channels_selectors);
}

/*****************************************************************************/

void sortTuyaDatapointsSelectors(int32_t selected_value) {

	addGUICommand(gui_cmd_sort_Tuya_datapoints_selectors, selected_value);
}

/*****************************************************************************/

void sortTuyaDatapointsSelectorsMain(int32_t select_value = -1) {

	if (Tuya_devices_tab_controls_table[Tuya_datapoint_id_selector] < 0xFFFF)
		buildTuyaDatapointsSelectJsonPayload(
		  select_value, 1,
		  Tuya_devices_tab_controls_table[Tuya_datapoint_id_selector]);
}

/*****************************************************************************/

void sortRemoteThermometerFunctionsSelectorsMain(int32_t select_value = -1) {

	if (local_channel_function_selector < 0xFFFF)
		buildRemoteThermometerLocalFunctionsSelectJsonPayload(
		  select_value, local_channel_function_selector);
}

/*****************************************************************************/

void sortCalculatedThermometerFunctionsSelectorsMain(
	int32_t select_value = -1) {

	if (local_channel_function_selector < 0xFFFF)
		buildCalculatedThermometerLocalFunctionsSelectJsonPayload(
		  select_value, local_channel_function_selector);
}

/*****************************************************************************/

bool buildCalculatedGPMLocalFunctionsSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,
	  "Select local channel function...", [&](auto add_function_option) {
		  constexpr uint8_t funcs_count =
		    sizeof(calculated_gpm_functions_names) /
		    sizeof(calculated_gpm_functions_names[0]);

		  for (uint8_t cgf = 1; cgf <= funcs_count; cgf++) {

			  if (!add_function_option(
			        cgf, calculated_gpm_functions_names[cgf - 1]))
				  return false;
		  }
		  return true;
	  });
}

/*****************************************************************************/

void sortCalculatedGPMFunctionsSelectorsMain(int32_t select_value = -1) {

	if (local_channel_function_selector < 0xFFFF)
		buildCalculatedGPMLocalFunctionsSelectJsonPayload(
		  select_value, local_channel_function_selector);
}

/*****************************************************************************/

bool buildLogicOperatorLocalFunctionsSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,
	  "Select logic operator...", [&](auto add_function_option) {
		  for (uint8_t op = PIN_LOGIC_OPERATOR_AND;
		       op < PIN_LOGIC_OPERATOR_MAX; op++) {

			  if (!add_function_option(op, pin_logic_operator_names[op]))
				  return false;
		  }
		  return true;
	  });
}

/*****************************************************************************/

void sortLogicOperatorFunctionsSelectorsMain(int32_t select_value = -1) {

	if (local_channel_function_selector < 0xFFFF)
		buildLogicOperatorLocalFunctionsSelectJsonPayload(
		  select_value, local_channel_function_selector);
}

/*****************************************************************************/
/*****************************************************************************/

bool buildLocalVirtualRelayFunctionsSelectJsonPayload(
  int32_t selected_value, uint16_t selector_id) {

	return buildSelectJsonPayloadGeneric(
	  selected_value, 1, &selector_id,
	  "Select local channel function...", [&](auto add_function_option) {
		  constexpr uint8_t funcs_count =
		    sizeof(local_virtual_relay_functions_names) /
		    sizeof(local_virtual_relay_functions_names[0]);

		  for (uint8_t vrf = 1; vrf <= funcs_count; vrf++) {

			  if (!add_function_option(
			        vrf, local_virtual_relay_functions_names[vrf - 1]))
				  return false;
		  }
		  return true;
	  });
}

/*****************************************************************************/

void sortLocalVirtualRelayFunctionsSelectorsMain(int32_t select_value = -1) {

	if (local_channel_function_selector < 0xFFFF)
		buildLocalVirtualRelayFunctionsSelectJsonPayload(
		  select_value, local_channel_function_selector);
}

/*****************************************************************************/

void GUI_onChannelDataChanged(int16_t channel_slot) {

	if (GUIstarted && (channel_selector < 0xFFFF) &&
	    (ESPUI.getControl(channel_selector)->getValueInt() == channel_slot)) {
		addGUICommand(gui_cmd_update_channel_info, -2);
	}
}

/*****************************************************************************/

void buildActionsTabGUI() {

	char general_purpose_gui_buffer[512] = {};

	char *working_str_ptr = "Local actions";
	auto actions_tab = ESPUI.addControl(
	  Control::Type::Tab, empty_str, working_str_ptr, Control::Color::Dark,
	  Control::noParent);

	z2s_channel_action_t new_action = {};

	working_str = "No actions";

	int16_t first_action = Z2S_findNextActionPosition(0);
	if (first_action >= 0) {

		current_action_id = first_action;
		current_action_counter = Z2S_getActionCounter(first_action);

		Z2S_loadAction(first_action, new_action);
	}
	
	actions_table_label_2 = ESPUI.addControl(
	  Control::Type::Label, "Table label", empty_str, Control::Color::Dark,
	  actions_tab);

	ESPUI.setPanelWide(actions_table_label_2, true);

	action_new_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "NEW ACTION", Control::Color::Dark,
	  actions_tab, actionsTableCallback, (void *)GUI_CB_ACTION_NEW_FLAG);

	action_edit_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "EDIT ACTION",
	  Control::Color::Dark, action_new_button, actionsTableCallback,
	  (void *)GUI_CB_ACTION_EDIT_FLAG);

	action_copy_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "COPY ACTION", Control::Color::Dark,
	  action_new_button, actionsTableCallback, (void *)GUI_CB_ACTION_COPY_FLAG);
	
	action_chain_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "CHAIN ACTION", Control::Color::Dark,
	  action_new_button, actionsTableCallback, (void *)GUI_CB_ACTION_CHAIN_FLAG);

	action_save_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "SAVE ACTION", Control::Color::Dark,
	  action_new_button, actionsTableCallback, (void *)GUI_CB_ACTION_SAVE_FLAG);

	action_cancel_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "CANCEL CHANGES",
	  Control::Color::Dark, action_new_button, actionsTableCallback,
	  (void *)GUI_CB_ACTION_CANCEL_FLAG);

	action_remove_button = ESPUI.addControl(
	  Control::Type::Button, empty_str, "DELETE ACTION", Control::Color::Dark,
	  action_new_button, actionsTableCallback, (void *)GUI_CB_ACTION_REMOVE_FLAG);

	action_state_label = ESPUI.addControl(
	  Control::Type::Label, empty_str, three_dots_str, Control::Color::Dark,
	  action_new_button);

	ESPUI.setPanelWide(action_new_button, true);

	action_details_label = ESPUI.addControl(
	  Control::Type::Label, "Action details", empty_str, Control::Color::Dark,
	  actions_tab);

	ESPUI.setElementStyle(action_details_label, clearLabelStyle);

	action_enabled_switcher = ESPUI.addControl(
	  Control::Type::Switcher, "action enabled" , (long int)0,
	  Control::Color::Dark, action_details_label, generalCallback);

	ESPUI.setElementStyle(
	  action_enabled_switcher, "width: calc(20% - 10px); min-width: "
		"80px; margin: 0 5px 10px 5px;");

	action_name_text = ESPUI.addControl(
	  Control::Type::Text, "action name (max 32 characters)", empty_str,
	  Control::Color::Dark, action_details_label, generalCallback);

	//ESPUI.getControl(action_name_text)->reserve(33);

	ESPUI.setElementStyle(
	  action_name_text, "width: calc(40% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	action_description_text = ESPUI.addControl(
	  Control::Type::Text, "action short description (max 127 characters)", 
		empty_str, Control::Color::Dark, action_details_label, generalCallback);

	//ESPUI.getControl(action_description_text)->reserve(128);

	ESPUI.setElementStyle(
	  action_description_text, "width: calc(40% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	action_source_channel_selector = ESPUI.addControl(
	  Control::Type::Select, "Source Supla channel", (long int)-1, 
		Control::Color::Dark, action_details_label, generalCallback);

	ESPUI.setElementStyle(
	  action_source_channel_selector, "width: calc(25% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	action_event_selector = ESPUI.addControl(
	  Control::Type::Select, "Supla event", (long int)-1, Control::Color::Dark,
	  action_details_label, generalCallback);

	ESPUI.setElementStyle(
	  action_event_selector, "width: calc(25% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	action_destination_channel_selector = ESPUI.addControl(
	  Control::Type::Select, "Destination Supla channel", (long int)-1, 
		Control::Color::Dark, action_details_label, generalCallback);

	ESPUI.setElementStyle(
	  action_destination_channel_selector, "width: calc(25% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	action_action_selector = ESPUI.addControl(
	  Control::Type::Select, "Supla action", (long int)-1, Control::Color::Dark,
	  action_details_label, actionSelectorCallback);

	ESPUI.setElementStyle(
	  action_action_selector, "width: calc(25% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	action_subaction_number = ESPUI.addControl(
	  Control::Type::Number, "Subaction ID", (long int)0,
	  Control::Color::Dark, action_details_label, generalMinMaxCallback,
	  (void *)100);

	ESPUI.setElementStyle(
	  action_subaction_number, "width: calc(30% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	working_str = "0.00";
	action_condition_threshold_1_number = ESPUI.addControl(
	  Control::Type::Text, "condition main threshold value (for =, >, <, ≥, ≤)"
		"<br>enter number e.g. 21.5 or -8.0", working_str, Control::Color::Dark,
	  action_details_label, generalCallback);

	ESPUI.setElementStyle(
	  action_condition_threshold_1_number, "width: calc(35% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	action_condition_threshold_2_number = ESPUI.addControl(
	  Control::Type::Text, "condition secondary threshold value (only for"
		" between)<br>enter number e.g. 21.5 or -8.0", working_str, 
		Control::Color::Dark, action_details_label, generalCallback);
	
	ESPUI.setElementStyle(
	  action_condition_threshold_2_number, "width: calc(35% - 10px); min-width: "
		"220px; margin: 0 5px 10px 5px;");

	ESPUI.setPanelWide(action_details_label, true);

	enableActionDetails(false);
	updateActionButtons();
}

/*****************************************************************************/

/*****************************************************************************/

void enableIrTable(bool enable) {
  
	char json_payload[256];
  snprintf(
    json_payload, sizeof(json_payload),
    "{\"type\":\"EXEC_JS\",\"code\":\" setTableDisabled('id%u', %s); \"}",
    ir_codes_table_label, enable ? "false" : "true");
  sendWsTextAllThrottled(json_payload, strlen(json_payload));
}

/*****************************************************************************/

void enableIrCodeDetails(bool enable) {

  if (!enable) {
    ESPUI.updateText(ir_code_name_text, empty_str);
    ESPUI.updateText(ir_code_base64_text, working_str);
  }
  enableControlStyle(ir_code_details_label, enable);
  enableControlStyle(ir_code_name_text, enable);
  enableControlStyle(ir_code_base64_text, enable);
}

/*****************************************************************************/

void updateIrCodeButtons() {

  bool has_device = (current_ir_device_id >= 0);
  bool has_selected_code = (current_ir_code_id >= 0);
  bool is_viewing = (current_ir_gui_state == VIEW_IR_CODE);
  bool is_learning = ir_code_learning_gui_active;

  enableControlStyle(ir_device_selector, is_viewing && !is_learning);

  enableControlStyle(ir_code_new_button, is_viewing && !is_learning);
  enableControlStyle(
    ir_code_edit_button, is_viewing && has_selected_code && !is_learning);
  enableControlStyle(
    ir_code_copy_button, is_viewing && has_selected_code && !is_learning);
  enableControlStyle(
    ir_code_remove_button, is_viewing && has_selected_code && !is_learning);

  enableControlStyle(ir_code_save_button, !is_viewing && !is_learning);
  enableControlStyle(ir_code_cancel_button, !is_viewing || is_learning);

  enableControlStyle(ir_code_learn_button, has_device && !is_learning);
  enableControlStyle(
    ir_code_send_button,
    has_device && is_viewing && has_selected_code && !is_learning);
}

/*****************************************************************************/

void buildIrRemoteTabGUI() {

  int16_t first_ir_code = irCodesStorage.findNext(0);

  if (first_ir_code >= 0) {
    current_ir_code_id = first_ir_code;
    current_ir_code_counter = irCodesStorage.getCounter(first_ir_code);
  }
	
	auto ir_tab = ESPUI.addControl(
    Control::Type::Tab, empty_str, "IR remote devices",
    Control::Color::Dark, Control::noParent);
  
  ir_device_selector = ESPUI.addControl(
    Control::Type::Select, "IR ZigBee devices", (long int)-1,
    Control::Color::Dark, ir_tab, irDeviceSelectorCallback);

  // Panel 2: IR Device Manufacturer / Model Label
  working_str = three_dots_str;
  ir_device_info_label = ESPUI.addControl(
    Control::Type::Label, "IR ZigBee device", working_str,
    Control::Color::Dark, ir_tab);

  // Panel 3: IR Commands Table
  ir_codes_table_label = ESPUI.addControl(
    Control::Type::Label, "IR commands table", empty_str,
    Control::Color::Dark, ir_tab);
  ESPUI.setPanelWide(ir_codes_table_label, true);

  // Panel 4: Action & Learn Buttons
  ir_code_new_button = ESPUI.addControl(
    Control::Type::Button, "IR commands management", "ADD CODE",
    Control::Color::Dark, ir_tab, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_NEW_FLAG);

  ir_code_edit_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "EDIT CODE",
    Control::Color::Dark, ir_code_new_button, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_EDIT_FLAG);

  ir_code_copy_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "COPY CODE",
    Control::Color::Dark, ir_code_new_button, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_COPY_FLAG);

  ir_code_save_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "SAVE CODE",
    Control::Color::Dark, ir_code_new_button, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_SAVE_FLAG);

  ir_code_cancel_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "CANCEL",
    Control::Color::Dark, ir_code_new_button, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_CANCEL_FLAG);

  ir_code_remove_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "DELETE CODE",
    Control::Color::Alizarin, ir_code_new_button, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_REMOVE_FLAG);

  ir_code_learn_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "LEARN NEW CODE",
    Control::Color::Emerald, ir_code_new_button, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_LEARN_FLAG);

  ir_code_send_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "TEST / SEND CODE",
    Control::Color::Dark, ir_code_new_button, irCodesTableCallback,
    (void *)GUI_CB_IR_CODE_SEND_FLAG);

  ir_code_state_label = ESPUI.addControl(
    Control::Type::Label, empty_str, three_dots_str,
    Control::Color::Dark, ir_code_new_button);

  ESPUI.setPanelWide(ir_code_new_button, true);

  // Panel 5: IR Code Editor (Name + Base64 Textarea)
  ir_code_details_label = ESPUI.addControl(
    Control::Type::Label, "IR command details", empty_str,
    Control::Color::Dark, ir_tab);
  ESPUI.setElementStyle(ir_code_details_label, clearLabelStyle);

  ir_code_name_text = ESPUI.addControl(
    Control::Type::Text, "Command name (max 31 characters)", empty_str,
    Control::Color::Dark, ir_code_details_label, generalCallback);
  //ESPUI.getControl(ir_code_name_text)->reserve(32);
  ESPUI.setElementStyle(
    ir_code_name_text,
    "width: calc(30% - 10px); min-width: 200px; margin: 0 5px 10px 5px;");

  ir_code_base64_text = ESPUI.addControl(
    Control::Type::Text, "Base64 IR code (click LEARN NEW CODE or paste Base64)",
    empty_str, Control::Color::Dark, ir_code_details_label, generalCallback);
  //ESPUI.getControl(ir_code_base64_text)->reserve(IR_CODE_BASE64_MAX_SIZE);

  BasicControl *ir_base64_textarea = ESPUI.getControl(ir_code_base64_text);
  ir_base64_textarea->control_flags |= CONTROL_FLAG_TEXTAREA;
  ir_base64_textarea->rows = 4;
  ir_base64_textarea->cols = 64;

  ESPUI.setElementStyle(
    ir_code_base64_text,
    "resize: none; width: calc(70% - 10px); min-width: 260px; "
    "margin: 0 5px 10px 5px;");

  ESPUI.setPanelWide(ir_code_details_label, true);

  enableIrCodeDetails(false);
  updateIrCodeButtons();
}

/*****************************************************************************/

void Z2S_initWebGUI() {

	clusters_attributes_table[clusters_attributes_device_selector] = 0xFFFF;
	clusters_attributes_table[device_attribute_id_selector] = 0xFFFF;
	clusters_attributes_table[device_attribute_value_selector] = 0xFFFF;

	Tuya_devices_tab_controls_table[Tuya_device_selector] = 0xFFFF;
	Tuya_devices_tab_controls_table[Tuya_datapoint_id_selector] = 0xFFFF;
}


uint16_t Z2S_getGUIBuildControlFlags(gui_modes_t mode) {

	uint16_t gui_build_control_flags = 0x0000;

	switch (mode) {


		case no_gui_mode:

			gui_build_control_flags = 0x0000;
			break;


		case minimal_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE;
			}
			break;


		case standard_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_ACTIONS | 
					GUI_BUILD_CONTROL_FLAG_PO;
			}
			break;


		case extended_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_ACTIONS | 
					GUI_BUILD_CONTROL_FLAG_PO | 
					GUI_BUILD_CONTROL_FLAG_CA;
			}
			break;


		case full_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_ACTIONS | 
					GUI_BUILD_CONTROL_FLAG_PO | 
					GUI_BUILD_CONTROL_FLAG_CA | 
					GUI_BUILD_CONTROL_FLAG_TCC;
			}
			break;


		case full_ad_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_ACTIONS | 
					GUI_BUILD_CONTROL_FLAG_PO | 
					GUI_BUILD_CONTROL_FLAG_CA | 
					GUI_BUILD_CONTROL_FLAG_AD | 
					GUI_BUILD_CONTROL_FLAG_TCC;
			}
			break;


		case full_sb_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_ACTIONS | 
					GUI_BUILD_CONTROL_FLAG_CA | 
					GUI_BUILD_CONTROL_FLAG_SB | 
					GUI_BUILD_CONTROL_FLAG_TCC;
			}
			break;


		case developer_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_CA | 
					GUI_BUILD_CONTROL_FLAG_AD | 
					GUI_BUILD_CONTROL_FLAG_TCC;
			}
			break;


		case supla_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_ACTIONS |
					GUI_BUILD_CONTROL_FLAG_PO;
			}
			break;


		case gateway_ca_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_CA;
			}
			break;


		case gateway_tcc_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_TCC;
			}
			break;


		case gateway_ca_tcc_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_CA | 
					GUI_BUILD_CONTROL_FLAG_TCC;
			}
			break;


		case gateway_devices_channels_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS;
			}
			break;


		case gateway_no_local_actions_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_CA | 
					GUI_BUILD_CONTROL_FLAG_TCC;
			}
			break;


		case standard_ad_gui_mode:
			{

				gui_build_control_flags =
				  GUI_BUILD_CONTROL_FLAG_GATEWAY | 
					GUI_BUILD_CONTROL_FLAG_CREDENTIALS | 
					GUI_BUILD_CONTROL_FLAG_ZIGBEE | 
					GUI_BUILD_CONTROL_FLAG_DEVICES | 
					GUI_BUILD_CONTROL_FLAG_CHANNELS | 
					GUI_BUILD_CONTROL_FLAG_ACTIONS | 
					GUI_BUILD_CONTROL_FLAG_PO | 
					GUI_BUILD_CONTROL_FLAG_AD;
			}
			break;
	}
	return gui_build_control_flags;
}


void Z2S_buildWebGUI(gui_modes_t mode, uint32_t gui_custom_flags) {

    //Z2S_PsramScope psram_scope;

	if (GUIbuilt) {

		log_i(" GUI already built...");

		return;
	}

	log_i(" GUI building STARTED...");

	log_i(
		"getFreeHeap %u, getMinFreeHeap %u, getMaxAllocHeap %u", 
		ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());


	ESPUI.sliderContinuous = true;
	//ESPUI.setVerbosity(Verbosity::VerboseJSON);
	ESPUI.captivePortal = false;

	gui_commands_queue = xQueueCreate(
	  GUI_COMMANDS_POOL_SIZE, sizeof(gui_command_msg_t));

	uint16_t gui_build_control_flags = 0x000;

	if (gui_custom_flags)
		gui_build_control_flags = gui_custom_flags;
	else
		gui_build_control_flags = Z2S_getGUIBuildControlFlags(mode);

	clusters_attributes_table[clusters_attributes_device_selector] = 0xFFFF;
	Tuya_devices_tab_controls_table[Tuya_device_selector] = 0xFFFF;

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_GATEWAY) {

		buildGatewayTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_CREDENTIALS) {

		buildCredentialsGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_ZIGBEE) {

		buildZigbeeTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_DEVICES) {

		buildDevicesTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_CHANNELS) {

		buildChannelsTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_ACTIONS) {

		buildActionsTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_PO) {

		buildPushoverTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_CA) {

		buildClustersAttributesTab();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_AD) {

		buildAdvancedDevicesTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_TCC) {

		buildTuyaCustomClusterTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_SB) {

		buildSwitchBotTabGUI();
	}

	if (gui_build_control_flags & GUI_BUILD_CONTROL_FLAG_IR) {
		buildIrRemoteTabGUI();
	}

#if Z2S_ENABLE_LUA
	if (Z2S_LuaEngine::instance().isEnabled()) Z2S_buildLuaWebGUI();
#endif

#if defined(USE_TFT_DISPLAY)
	tftWebBuildTab();
#endif

	//buildAllChannelSelectors();

	log_i(" ...GUI building FINISHED");

	Z2S_logGuiStrStats("built");

	log_i(
		"getFreeHeap %u, getMinFreeHeap %u, getMaxAllocHeap %u", 
		ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());

	GUIbuilt = true;
	ESPUI.setOnWsConnectCallback(onWsConnectCallback);
	ESPUI.setWsMaxClientsFn(guiMaxWsClients);
	ESPUI.setOnWsCustomCmdCallback(onWsCustomCmdCallback);
	ESPUI.setOnRestartRequestCallback(onRestartRequestCallback);
}

/*****************************************************************************/

static volatile bool s_http_ota_restart_pending = false;

// partition backup script: web/z2s_backup.js, gzip in z2s_web_assets.h

/*****************************************************************************/

void Z2S_startWebGUI() {

	//Z2S_PsramScope psram_scope;
	
	log_i("STARTING WEB GUI");

	esp_log_level_set("async_ws", ESP_LOG_ERROR);

	log_i(
	  "getFreeHeap %u, getMinFreeHeap %u, getMaxAllocHeap %u",
	  ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());

	Z2S_applyGuiHostNames();
	ESPUI.begin("ZIGBEE <=> SUPLA CONTROL PANEL");

#if Z2S_ENABLE_LUA
  if (Z2S_LuaEngine::instance().isEnabled()) Z2S_registerLuaHttpEndpoints();
#endif

#if defined(USE_TFT_DISPLAY)
  tftWebRegisterRoutes();
#endif

	GUIstarted = true;
	handleGatewayEvent(Z2S_SUPLA_EVENT_ON_GUI_STARTED);

	static bool custom_routes_registered = false;
	AsyncWebServer *server = ESPUI.WebServer();

	if (server && !custom_routes_registered) {
		
		custom_routes_registered = true;

		server->on("/z2s_backup.js", HTTP_GET, [](AsyncWebServerRequest *request) {
			AsyncWebServerResponse *response =
			  request->beginResponse(200, "application/javascript", Z2S_BACKUP_JS_GZ,
			                         Z2S_BACKUP_JS_GZ_LEN);
			response->addHeader("Content-Encoding", "gzip");
			response->addHeader("Cache-Control", "no-store");
			response->addHeader("Connection", "close");
			request->send(response);
		});

		static AsyncWebServerRequest *s_ota_upload_req = nullptr;
		static uint32_t s_ota_upload_ms                = 0;  // last chunk written
		static size_t s_ota_max_bytes                  = 0;

		/*-------- Update Center: GitHub online update --------*/
		// handlers only queue work - the network jobs run in the OTA worker

		server->on("/ota/status", HTTP_GET, [](AsyncWebServerRequest *request) {
			char json[640];
			Z2S_otaStatusJson(json, sizeof(json));
			AsyncWebServerResponse *response =
			  request->beginResponse(200, "application/json", json);
			response->addHeader("Cache-Control", "no-store");
			request->send(response);
		});

		server->on("/ota/check", HTTP_POST, [](AsyncWebServerRequest *request) {
			if (Z2S_otaIsBusy()) {
				request->send(409, "text/plain", "Another update job is running");
				return;
			}
			if (!addGUICommand(gui_cmd_check_github_ota)) {
				request->send(503, "text/plain", "Gateway busy - try again");
				return;
			}
			request->send(202, "text/plain", "Checking");
		});

		server->on("/ota/install", HTTP_POST, [](AsyncWebServerRequest *request) {
			const AsyncWebParameter *p = request->getParam("target");
			Z2SOtaTarget target = Z2SOtaTarget::NONE;
			if (p) {
				if (p->value() == "gateway") target = Z2SOtaTarget::GATEWAY;
				else if (p->value() == "ncp") target = Z2SOtaTarget::NCP;
				else if (p->value() == "all") target = Z2SOtaTarget::ALL;
			}
			if (target == Z2SOtaTarget::NONE) {
				request->send(400, "text/plain", "Bad target");
				return;
			}
			if (Z2S_otaIsBusy()) {
				request->send(409, "text/plain", "Another update job is running");
				return;
			}
			if (!addGUICommand(gui_cmd_perform_github_ota, (int32_t)target)) {
				request->send(503, "text/plain", "Gateway busy - try again");
				return;
			}
			request->send(202, "text/plain", "Starting");
		});

		server->on("/ota/ncp_reset", HTTP_POST, [](AsyncWebServerRequest *request) {
			if (!Z2S_otaNcpSupported()) {
				request->send(409, "text/plain", "C6 NCP reset not supported on this build");
				return;
			}
			if (Z2S_otaIsBusy()) {
				request->send(409, "text/plain", "Another update job is running");
				return;
			}
			if (!addGUICommand(gui_cmd_reset_ncp)) {
				request->send(503, "text/plain", "Gateway busy - try again");
				return;
			}
			request->send(202, "text/plain", "Restarting C6 NCP");
		});

		server->on("/ota/cloud", HTTP_POST, [](AsyncWebServerRequest *request) {
			const AsyncWebParameter *p = request->getParam("on");
			if (!p) {
				request->send(400, "text/plain", "Missing parameter");
				return;
			}
			if (!isHardwareCapableOfOta()) {
				request->send(409, "text/plain", "Hardware not capable of OTA");
				return;
			}
			int32_t on = (p->value() == "1") ? 1 : 0;
			if (!addGUICommand(gui_cmd_enable_cloud_ota, on)) {
				request->send(503, "text/plain", "Gateway busy - try again");
				return;
			}
			request->send(202, "text/plain", on ? "Enabling" : "Disabling");
		});

		/*-------- Update Center: uploaded Zigbee OTA file --------*/
		// registered before "/zigbee_ota" - that route also matches sub-paths

		server->on("/zigbee_ota/info", HTTP_GET, [](AsyncWebServerRequest *request) {

			esp_zb_ota_image_header_t hdr = {};
			size_t file_size = 0;
			size_t hdr_read = 0;
			bool present = false;
			bool uploading = false;

			if (Z2S_initLittleFs() && Z2S_lockFs()) {
				uploading = (s_ota_upload_req != nullptr);
				if (!uploading && LittleFS.exists(Z2S_ZIGBEE_OTA_FILE)) {
					File f = LittleFS.open(Z2S_ZIGBEE_OTA_FILE, "r");
					if (f) {
						present = true;
						file_size = f.size();
						hdr_read = f.read((uint8_t *)&hdr, sizeof(hdr));
						f.close();
					}
				}
				Z2S_unlockFs();
			}

			bool valid = (hdr_read == sizeof(hdr)) &&
			             (hdr.upgrade_file_id == OTA_UPGRADE_FILE_MAGIC_VALUE);
			bool busy = uploading || Z2S_isZigbeeOtaTransferActive();

			char json[200];
			snprintf(
			  json, sizeof(json),
			  "{\"present\":%d,\"size\":%u,\"mfr\":\"0x%04X\","
			  "\"type\":\"0x%04X\",\"ver\":\"0x%08lX\",\"valid\":%d,"
			  "\"busy\":%d}",
			  present ? 1 : 0, (unsigned)file_size,
			  valid ? hdr.manufacturer_id : 0, valid ? hdr.image_type : 0,
			  valid ? (unsigned long)hdr.file_version : 0UL,
			  valid ? 1 : 0, busy ? 1 : 0);

			AsyncWebServerResponse *response =
			  request->beginResponse(200, "application/json", json);
			response->addHeader("Cache-Control", "no-store");
			request->send(response);
		});

		server->on("/zigbee_ota/clear", HTTP_POST, [](AsyncWebServerRequest *request) {

			if (Z2S_isZigbeeOtaTransferActive()) {
				request->send(
				  409, "text/plain", "The file is being sent to a device");
				return;
			}

			// Z2S_initLittleFs() BEFORE Z2S_lockFs() - the mutex is not recursive
			if (!Z2S_initLittleFs() || !Z2S_lockFs()) {
				request->send(503, "text/plain", "File system busy - try again");
				return;
			}

			int code = 200;
			const char *msg = "Deleted";

			if (s_ota_upload_req != nullptr) {
				code = 409;
				msg = "An upload is in progress";
			} else if (!LittleFS.exists(Z2S_ZIGBEE_OTA_FILE)) {
				msg = "No file";
			} else if (!LittleFS.remove(Z2S_ZIGBEE_OTA_FILE)) {
				code = 500;
				msg = "Delete failed";
			}

			Z2S_unlockFs();

			if (code == 200) {
				log_i("Zigbee OTA file cleared (%s)", msg);
			}
			request->send(code, "text/plain", msg);
		});

		// Redirect /zigbee_ota to the unified /update#zigbee page
		server->on("/zigbee_ota", HTTP_GET, [](AsyncWebServerRequest *request) {
			request->redirect("/update#zigbee");
		});

		server->on(
		  "/upload_zigbee_ota", HTTP_POST,
		  [](AsyncWebServerRequest *request) {
			  // Runs after the whole body was parsed. The per-request state in
			  // _tempObject holds the first failure reason; the request frees it.
			  ZbOtaUploadState *st = static_cast<ZbOtaUploadState *>(request->_tempObject);

			  bool ok         = false;
			  int code        = 500;
			  const char *msg = "Upload failed";

			  if (st == nullptr) {
				  code = 400;
				  msg  = "No file received";
			  } else if (st->failed) {
				  code = st->code;
				  msg  = st->err;
			  }

			  if (Z2S_lockFs(Z2S_OTA_UPLOAD_FINISH_LOCK_MS)) {
				  if (s_ota_upload_req == request) {
					  ok = (st != nullptr) && !st->failed;
					  if (!ok) {
						  // a chunk may have been skipped (lock timeout) with the file
						  // still open - never leave a partial image behind
						  if (request->_tempFile) {
							  request->_tempFile.close();
						  }
						  LittleFS.remove(Z2S_ZIGBEE_OTA_FILE);
					  }
					  s_ota_upload_req = nullptr;
					  s_ota_max_bytes  = 0;
				  }
				  Z2S_unlockFs();
			  } else {
				  // ownership is released in onDisconnect; the file is complete
				  // only if no chunk failed and the final chunk closed it
				  ok = (st != nullptr) && !st->failed && !request->_tempFile &&
				       (s_ota_upload_req == request);
				  if (!ok && (st == nullptr || !st->failed)) {
					  code = 503;
					  msg  = "File system busy - try again";
				  }
			  }

			  if (ok) {
				  log_i("Zigbee OTA upload: OK");
				  request->send(200, "text/plain", "Upload OK");
			  } else {
				  log_w("Zigbee OTA upload: failed (%s)", msg);
				  request->send(code, "text/plain", msg);
			  }
		  },
		  [](AsyncWebServerRequest *request, String filename, size_t index,
		     uint8_t *data, size_t len, bool final) {
			  static constexpr const char *OTA_DIR = "/zigbee_ota";
			  static constexpr const char *OTA_DST = Z2S_ZIGBEE_OTA_FILE;
			  // Keep headroom for LittleFS COW blocks, Z2S storage, and Supla config
			  static constexpr size_t OTA_FS_RESERVE_BYTES = 64 * 1024;

			  ZbOtaUploadState *st = static_cast<ZbOtaUploadState *>(request->_tempObject);

			  if (index == 0 && st == nullptr) {
				  // the server's 3 s receive timeout would cut the upload during
				  // a LittleFS block erase or a Wi-Fi retransmit
				  request->client()->setRxTimeout(30);
				  // freed by the request destructor (free(_tempObject))
				  st = static_cast<ZbOtaUploadState *>(calloc(1, sizeof(ZbOtaUploadState)));
				  request->_tempObject = st;
				  if (st == nullptr) {
					  log_e("Zigbee OTA upload: out of memory");
					  return;
				  }
			  }

			  // after the first failure every further chunk is ignored -
			  // the response handler reports it and removes the partial file
			  if (st == nullptr || st->failed) {
				  return;
			  }

			  // Call Z2S_initLittleFs() BEFORE Z2S_lockFs() to avoid recursive mutex deadlock
			  if (index == 0 && !Z2S_initLittleFs()) {
				  log_e("Zigbee OTA upload: LittleFS init failed");
				  zbOtaUploadFail(st, 500, "File system not available");
				  return;
			  }

			  if (!Z2S_lockFs()) {
				  // this chunk is lost - the upload must fail, not report OK
				  log_e("Zigbee OTA upload: mutex timeout at offset %u", (unsigned)index);
				  zbOtaUploadFail(st, 503, "File system busy - try again");
				  return;
			  }

			  if (index == 0) {
				  if (s_ota_upload_req != nullptr && s_ota_upload_req != request) {
					  if ((millis() - s_ota_upload_ms) < Z2S_OTA_UPLOAD_STALE_MS) {
						  log_w("Zigbee OTA upload: another upload is already in progress");
						  zbOtaUploadFail(st, 409, "Another upload is in progress");
						  Z2S_unlockFs();
						  return;
					  }
					  // previous upload stopped sending data and was never released
					  log_w("Zigbee OTA upload: taking over a stale upload");
					  s_ota_upload_req = nullptr;
				  }

				  if (Z2S_isZigbeeOtaTransferActive()) {
					  log_w("Zigbee OTA upload: file is being sent to a device");
					  zbOtaUploadFail(st, 409, "The file is being sent to a device");
					  Z2S_unlockFs();
					  return;
				  }

				  s_ota_upload_req = request;
				  s_ota_upload_ms  = millis();
				  s_ota_max_bytes  = 0;

				  request->onDisconnect([request]() {
					  if (Z2S_lockFs()) {
						  // only the owner may touch the file - a stale request must
						  // not delete the upload that took over from it
						  if (s_ota_upload_req == request) {
							  if (request->_tempFile) {
								  request->_tempFile.close();
								  LittleFS.remove(OTA_DST);
							  }
							  s_ota_upload_req = nullptr;
							  s_ota_max_bytes  = 0;
						  }
						  Z2S_unlockFs();
					  }
				  });

				  if (!LittleFS.exists(OTA_DIR) && !LittleFS.mkdir(OTA_DIR)) {
					  log_e("Zigbee OTA upload: failed to create %s", OTA_DIR);
					  zbOtaUploadFail(st, 500, "Cannot create /zigbee_ota folder");
					  Z2S_unlockFs();
					  return;
				  }

				  // Reclaim all flash blocks from the previous OTA file before measuring free space
				  if (LittleFS.exists(OTA_DST)) {
					  LittleFS.remove(OTA_DST);
				  }

				  size_t total_bytes = LittleFS.totalBytes();
				  size_t used_bytes  = LittleFS.usedBytes();
				  size_t free_bytes  = (total_bytes > used_bytes) ? (total_bytes - used_bytes) : 0;

				  if (free_bytes <= OTA_FS_RESERVE_BYTES) {
					  log_e("Zigbee OTA upload: insufficient LittleFS space (free=%u B)",
					        (unsigned)free_bytes);
					  zbOtaUploadFail(st, 507, "Not enough free space on the gateway");
					  Z2S_unlockFs();
					  return;
				  }

				  s_ota_max_bytes = free_bytes - OTA_FS_RESERVE_BYTES;

				  request->_tempFile = LittleFS.open(OTA_DST, "w");
				  if (!request->_tempFile) {
					  log_e("Zigbee OTA upload: failed to open %s", OTA_DST);
					  zbOtaUploadFail(st, 500, "Cannot create the OTA file");
					  Z2S_unlockFs();
					  return;
				  }
			  }

			  if (s_ota_upload_req != request) {
				  // ownership was lost (stale take-over) - stop writing
				  zbOtaUploadFail(st, 409, "Upload was interrupted");
				  Z2S_unlockFs();
				  return;
			  }

			  s_ota_upload_ms = millis();

			  if (len > 0 && request->_tempFile) {
				  if ((index + len) > s_ota_max_bytes) {
					  log_e("Zigbee OTA upload: file exceeds safe LittleFS budget (%u > %u B)",
					        (unsigned)(index + len), (unsigned)s_ota_max_bytes);
					  zbOtaUploadFail(st, 413, "File too large for the free space on the gateway");
					  request->_tempFile.close();
					  LittleFS.remove(OTA_DST);
				  } else {
					  size_t written = request->_tempFile.write(data, len);
					  if (written != len) {
						  log_e("Zigbee OTA upload: short write (%u/%u B) at offset %u",
						        (unsigned)written, (unsigned)len, (unsigned)index);
						  zbOtaUploadFail(st, 500, "Write error on the gateway file system");
						  request->_tempFile.close();
						  LittleFS.remove(OTA_DST);
					  }
				  }
			  }

			  if (final && !st->failed) {
				  if (request->_tempFile) {
					  request->_tempFile.flush();
					  request->_tempFile.close();
				  }

				  if ((index + len) == 0) {
					  zbOtaUploadFail(st, 400, "The file is empty");
					  LittleFS.remove(OTA_DST);
				  }
			  }

			  Z2S_unlockFs();
		  });

		// channel list for writing Lua scripts (Supla channels tab link)
		Z2S_registerChannelsExportRoute(server);
#if Z2S_DIAG_ENABLED
		Z2S_registerDiagRoute(server);
#endif

		server->on("/partition", HTTP_GET, [](AsyncWebServerRequest *request) {
			const AsyncWebParameter *pLabel = request->getParam("label");
			const AsyncWebParameter *pType = request->getParam("type");
			const AsyncWebParameter *pSubtype = request->getParam("subtype");
			const AsyncWebParameter *pRaw = request->getParam("raw");

			if (!pLabel && !pType && !pSubtype) {
				request->send(400, "text/plain", "Bad request: missing parameter");
				return;
			}

			const char *label = pLabel ? pLabel->value().c_str() : nullptr;

#if defined(USE_GEMINI_PROTOCOL_HOST)
			if (label && strcmp(label, "zb_storage") == 0) {
				uint32_t zbSize = GeminiBridge::hostZbStorageSize();
				if (zbSize == 0) {
					request->send(503, "text/plain", "C6 NCP zb_storage unavailable");
					return;
				}
				AsyncWebServerResponse *response = request->beginChunkedResponse(
				  "application/octet-stream",
				  [zbSize](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
					  if (index >= zbSize) return 0;
					  size_t len = std::min<size_t>(maxLen, zbSize - index);
					  if (len > 512) len = 512;
					  return GeminiBridge::hostZbStorageRead(index, buffer, len) ? len : 0;
				  });
				response->addHeader("Content-Disposition", "attachment; filename=zb_storage.bin");
				response->addHeader("Cache-Control", "no-store");
				response->setContentLength(zbSize);
				request->send(response);
				return;
			}
#endif

			esp_partition_type_t type = pType
			  ? static_cast<esp_partition_type_t>(pType->value().toInt())
			  : ESP_PARTITION_TYPE_ANY;
			esp_partition_subtype_t subtype = pSubtype
			  ? static_cast<esp_partition_subtype_t>(pSubtype->value().toInt())
			  : ESP_PARTITION_SUBTYPE_ANY;
			bool raw = !(pRaw && strcmp(pRaw->value().c_str(), "false") == 0);

			const esp_partition_t *partition =
			  esp_partition_find_first(type, subtype, label);

			if (!partition) {
				request->send(404, "text/plain", "Partition not found");
				return;
			}

			bool is_spiffs =
			  (partition->subtype == ESP_PARTITION_SUBTYPE_DATA_SPIFFS) ||
			  (strcmp(partition->label, "spiffs") == 0);

			// Keep saveIfNeeded() OUTSIDE Z2S_lockFs() so LittleFsConfig::commit()
			// can acquire saveMutex without self-deadlocking.
			if (is_spiffs) {
				auto cfg = Supla::Storage::ConfigInstance();
				if (cfg) {
					cfg->saveIfNeeded();
				}
			}

			AsyncWebServerResponse *response = request->beginChunkedResponse(
			  "application/octet-stream",
			  [partition, raw, is_spiffs](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
				  if (index >= partition->size) return 0;
				  const size_t len = std::min<size_t>(maxLen, partition->size - index);

				  if (is_spiffs && !Z2S_lockFs()) {
					  return 0;
				  }
				  esp_err_t err = raw
				    ? esp_partition_read_raw(partition, index, buffer, len)
				    : esp_partition_read(partition, index, buffer, len);
				  if (is_spiffs) {
					  Z2S_unlockFs();
				  }

				  return (err == ESP_OK) ? len : 0;
			  });

			char disp_hdr[64];
			snprintf(
			  disp_hdr, sizeof(disp_hdr), "attachment; filename=%s.bin",
			  partition->label);
			response->addHeader("Content-Disposition", disp_hdr);
			response->addHeader("Cache-Control", "no-store");
			response->setContentLength(partition->size);

			request->send(response);
		});
	}

	log_i(
	  "getFreeHeap %u, getMinFreeHeap %u, getMaxAllocHeap %u",
	  ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());
}
/*****************************************************************************/

void Z2S_stopWebGUI() {

	log_i("STOPPING WEB GUI");

	if (ESPUI.WebServer())
		ESPUI.WebServer()->end();
	GUIstarted = false;
	current_Tuya_payload_label = 0;
}

/*****************************************************************************/

bool Z2S_isGUIStarted() {

	return GUIstarted;
}

/*****************************************************************************/

bool Z2S_isGUIBuilt() {

	return GUIbuilt;
}

/*****************************************************************************/

#if Z2S_ENABLE_LUA
static bool s_http_ota_lua_paused = false;
#endif

void onUpdateBegin(const UpdateType type, int &result) {

	if (Z2S_otaIsBusy()) {
		// the GitHub update owns the flash update session
		log_w("HTTP OTA refused - a GitHub update is running");
		updateServer.setUpdaterError("a GitHub update is running - wait for it to finish");
		result = UpdateResult::UPDATE_ERROR;
		return;
	}

	Z2S_rgbLedOverride(255, 0, 255);

#if Z2S_ENABLE_LUA
	// as for the GitHub update: on the C6 the Lua arena holds the memory
	// that Wi-Fi receive buffers and the upload need
	s_http_ota_lua_paused = false;
	if (type == UpdateType::FIRMWARE) {
		s_http_ota_lua_paused = Z2S_LuaEngine::instance().pauseForUpdate();
		if (s_http_ota_lua_paused) log_i("HTTP OTA: Lua stopped, arena freed");
	}
#endif

	if (type == UpdateType::FILE_SYSTEM) {
		log_i("Filesystem OTA begin - locking and unmounting LittleFS");
		disableZ2SNotifications();
#if Z2S_ENABLE_LUA
		Z2S_LuaEngine::instance().requestStop();
#endif
		Z2S_endLittleFs(true);
	}
}
/*****************************************************************************/

void onUpdateEnd(const UpdateType type, int &result) {

	Z2S_rgbLedRelease();

#if Z2S_ENABLE_LUA
	if (result != UpdateResult::UPDATE_OK && s_http_ota_lua_paused) {
		s_http_ota_lua_paused = false;
		Z2S_LuaEngine::instance().resumeAfterUpdate();
	}
#endif

	if (result == UpdateResult::UPDATE_OK) {
		log_i("HTTP OTA finished successfully - scheduling clean soft restart");
		s_http_ota_restart_pending = true;
	} 
	else if (type == UpdateType::FILE_SYSTEM) {
		// Partition may have been partially erased and LittleFS is unmounted;
		// reboot so LittleFS remounts cleanly on next boot.
		log_e("Filesystem OTA failed - scheduling restart");
		s_http_ota_restart_pending = true;
	}
}

/*****************************************************************************/

void Z2S_startUpdateServer() {

	if (ESPUI.WebServer()) {
		updateServer.setup(ESPUI.WebServer());
		updateServer.onUpdateBegin = onUpdateBegin;
		updateServer.onUpdateEnd = onUpdateEnd;
	}
}

/*****************************************************************************/

// "General information" is built once - rebuild it after a channel change
static void refreshGatewayGeneralInfoOnChannelChange(
  char *buf, uint16_t buf_max_len) {

	if (!Zigbee.started() ||
	    (esp_zb_get_current_channel() == gateway_info_channel))
		return;

	fillGatewayGeneralnformation(buf, buf_max_len);
	updateLabel_P(gateway_general_info, buf);
}

void Z2S_updateWebGUI() {

	Z2S_LOCAL_BUF(char, memory_info_gui_buffer, GATEWAY_STATUS_SIZE,
	              GATEWAY_STATUS_SIZE);

	refreshGatewayGeneralInfoOnChannelChange(memory_info_gui_buffer, 768);

	/*if (ESPUI.WebSocket()) {
	
		ESPUI.WebSocket()->cleanupClients(2);
	}*/
	
	fillMemoryUptimeInformation(memory_info_gui_buffer, GATEWAY_STATUS_SIZE);

	updateLabel_P(gateway_memory_info, memory_info_gui_buffer);
	//ESPUI.updateLabel(gateway_memory_info, memory_info_gui_buffer);

#if Z2S_DIAG_ENABLED
	Z2S_updateDiagGUI();
#endif

	// GUI string buffer statistics every 15 minutes (fragmentation check).
	static uint32_t last_gui_str_stats_ms = 0;
	if (millis() - last_gui_str_stats_ms >= 15UL * 60UL * 1000UL) {
		last_gui_str_stats_ms = millis();
		Z2S_logGuiStrStats("runtime");
	}

	ESPUI.loop();
}

/*****************************************************************************/

void clusterCallbackCmd() {

	current_cluster_id = ESPUI.getControl(
	                            clusters_attributes_table[device_cluster_selector])
	                       ->getValueInt();

	log_i("cluster_id %li", current_cluster_id);

	ESPUI.updateNumber(
	  clusters_attributes_table[device_attribute_id_selector], -1);

	ESPUI.updateNumber(
	  clusters_attributes_table[device_attribute_type_selector], -1);

	ESPUI.updateNumber(
	  clusters_attributes_table[device_attribute_value_selector], -1);

	ESPUI.updateNumber(
	  clusters_attributes_table[device_attribute_size_number], 0);
	ESPUI.updateNumber(clusters_attributes_table[device_attribute_id_text], 0);
	ESPUI.updateNumber(
	  clusters_attributes_table[device_attribute_value_text], 0);

	sortAttributesSelectors();

	attributeCallback(nullptr, -1, nullptr);
}

/*****************************************************************************/

#if Z2S_ENABLE_SUPLAN
// After a new ID or source, the server needs a moment to answer: show the
// status once more then
static int16_t  suplan_refresh_slot = -1;
static uint32_t suplan_refresh_ms   = 0;

static void showSupLanRemoteStatus(int16_t channel_slot) {

	updateChannelInfoLabel(channel_slot, false);
	suplan_refresh_ms   = millis();
	suplan_refresh_slot = channel_slot;
}
#endif

void Z2S_loopWebGUI() {

#if Z2S_ENABLE_SUPLAN
	if ((suplan_refresh_slot >= 0) && (millis() - suplan_refresh_ms >= 4000)) {

		const int16_t slot = suplan_refresh_slot;
		suplan_refresh_slot = -1;
		if (ESPUI.getControl(channel_selector)->getValueInt() == slot)
			updateChannelInfoLabel(slot, false);
	}
#endif

	// The status panel is built before the clock is synced and refreshed only
	// every 60 s - refresh it once as soon as the time is valid (local time,
	// sunrise / sunset)
	static bool clock_valid_shown = false;

	if (!clock_valid_shown && Supla::Clock::IsReady() &&
	    (time(nullptr) >= Z2S_SOLAR_MIN_VALID_TIME)) {

		clock_valid_shown = true;
		Z2S_updateWebGUI();
	}

	if (s_http_ota_restart_pending) {
		
		s_http_ota_restart_pending = false;
		SuplaDevice.scheduleSoftRestart(1000);
	}

	if (gui_commands_queue == nullptr) {
		return;
	}

	uint32_t local_func = 0;

	gui_command_msg_t pending_gui_command;

	if (xQueueReceive(
					gui_commands_queue, &pending_gui_command, 0) == pdTRUE) {
	
		switch (pending_gui_command.gui_command) {


			case gui_cmd_synchronize_all: {
				
				log_i("gui_cmd_synchronize_all");
				
				sortActionsEventsSelectorsMain();
				sortClustersSelectorsMain();
				sortAttributesSelectorsMain();
				sortAttributeValuesSelectorsMain();
				sortTuyaDatapointsSelectorsMain();
			} break;


			case gui_cmd_check_github_ota: {

				if (!Z2S_otaStartCheck())
					log_w("GitHub check not started - OTA job running");
			} break;


			case gui_cmd_perform_github_ota: {

				char err[96];
				Z2S_otaStartInstall(
				  (Z2SOtaTarget)pending_gui_command.gui_command_value,
				  err, sizeof(err));
			} break;


			case gui_cmd_reset_ncp: {

				Z2S_otaStartNcpReset();
			} break;


			case gui_cmd_enable_cloud_ota: {

				uint8_t enable_cloud_ota =
				  (pending_gui_command.gui_command_value && isHardwareCapableOfOta())
				  ? 1 : 0;

				if (enable_cloud_ota == _enable_cloud_ota)
					break;

				auto cfg = Supla::Storage::ConfigInstance();
				if (cfg && cfg->setUInt8(Z2S_ENABLE_CLOUD_OTA, enable_cloud_ota)) {

					if (enable_cloud_ota && cfg->getAutoUpdatePolicy() != 
								Supla::AutoUpdatePolicy::Disabled) {
						cfg->setAutoUpdatePolicy(Supla::AutoUpdatePolicy::Disabled);
					}
					cfg->commit();
				}

				_enable_cloud_ota = enable_cloud_ota;

				// Supla server keeps the "update supported" flag once registered,
				// so only enabling needs a reconnect (first registration). When
				// disabled again, Z2sGitHubSwUpdate refuses every Cloud request -
				// Cloud updates can't make a partition backup first.
				if (_enable_cloud_ota) {

					SuplaDevice.setAutomaticFirmwareUpdateSupported(true);
					Supla::Network::DisconnectProtocols();
				}
			} break;


			case gui_cmd_sort_channels_selectors:
				{

					sortChannelsSelectorsMain(pending_gui_command.gui_command_value);
				}
				break;


			case gui_cmd_sort_zbdevices_selectors:
				{

					sortZbDevicesSelectorsMain(pending_gui_command.gui_command_value);
				}
				break;


			case gui_cmd_sort_zbdevices_and_channels_selectors:
				{

					sortZbDevicesSelectorsMain();
					sortChannelsSelectorsMain();
				}
				break;


			case gui_cmd_sort_attributes_selectors:
				{

					sortAttributesSelectorsMain();
				}
				break;


			case gui_cmd_sort_attribute_values_selectors:
				{

					sortAttributeValuesSelectorsMain();
				}
				break;


			case gui_cmd_sort_Tuya_datapoints_selectors:
				{

					sortTuyaDatapointsSelectorsMain();
				}
				break;


			case gui_cmd_edit_actions_table: {

					sendActionRowEdit(
						actions_table_label_2, pending_gui_command.gui_command_value);
					enableActionsTable(true);
			} break;


			case gui_cmd_build_actions_table: {
					
				buildActionsTableJsonPayload(
					actions_table_label_2, pending_gui_command.gui_command_value);
				enableActionsTable(true);
			} break;


			case gui_cmd_edit_channel_data: {

					editChannelMain(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_edit_zbdevice_data: {

					editDeviceMain(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_valve_callback: {

					valveCallbackMain(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_update_channel_info: {

					updateChannelInfoLabel(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_update_zbdevice_info:
				{

					updateDeviceInfoLabel(pending_gui_command.gui_command_value);
				}
				break;

			case gui_cmd_remove_zbdevice: {

					removeDeviceCallbackCmd(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_cluster_callback:
				{

					clusterCallbackCmd();
				}
				break;


			case gui_cmd_Tuya_device_callback: {

					TuyaDeviceSelectorCmd(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_action_callback: {

					actionsTableCallbackCmd(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_Tuya_custom_cmd_callback:
				{

					TuyaCustomCmdMain(pending_gui_command.gui_command_value);
				}
				break;


			case gui_cmd_get_clusters_attributes_query_callback:
				{

					getClustersAttributesQueryMain(pending_gui_command.gui_command_value);
				}
				break;


			case gui_cmd_add_logic_gate: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_ACTION_HANDLER, 0, PIN_LOGIC_OPERATOR_AND);

				if (new_channel_slot >= 0) {

					Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(
						new_channel_slot);

					if (z2s_core) {

						auto *lah = static_cast<Supla::LocalActionHandlerWithTrigger *>(
							z2s_core->getZ2SElementPtr());
						
						if (lah) {
							lah->setLogicOperator(PIN_LOGIC_OPERATOR_AND, true);
						}
					}

					ESPUI.updateLabel(
						lah_status_label,
						"The local logical gate has been successfully added and is "
						"available for use (default AND - use menu to change function)");

					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_virtual_relay: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY,
					LOCAL_VIRTUAL_RELAY_FUNC_SWITCH_RESTORE);

				if (new_channel_slot >= 0) {

					ESPUI.updateLabel(
					  lah_status_label,
					  "The local virtual relay has been successfully added and is "
					  "available for use.");

					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_local_relay:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_GPIO_RELAY, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local relay has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_local_binary:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_GPIO_BINARY, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local binary has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_local_hvac:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_GPIO_HVAC, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local hvac has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_scan_onewire:
				scanOneWireMain(pending_gui_command.gui_command_value);
				break;

			case gui_cmd_add_local_ds18b20:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_GPIO_DS18B20, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local DS18B20 sensor has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_local_hcsr04:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_GPIO_HCSR04, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local HC-SR04 sensor has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_local_sht3x: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_GPIO_SHT3X, 0);
				
				if (new_channel_slot >= 0) {
					
					ESPUI.updateLabel(
						lah_status_label, 
						"The local SHT3x sensor has been successfully added and is "
						"available for use.");
					
					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_local_sht4x: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_GPIO_SHT4X, 0);
				
				if (new_channel_slot >= 0) {
					
					ESPUI.updateLabel(
						lah_status_label, 
						"The local SHT4x sensor has been successfully added and is "
						"available for use.");
					
					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_local_bh1750: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_GPIO_BH1750, 0);
				
				if (new_channel_slot >= 0) {
					
					ESPUI.updateLabel(
						lah_status_label, 
						"The local BH1750 sensor has been successfully added and is "
						"available for use.");
					
					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_local_max44009: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_GPIO_MAX44009, 0);
				
				if (new_channel_slot >= 0) {
					
					ESPUI.updateLabel(
						lah_status_label, 
						"The local MAX44009 sensor has been successfully added and is "
						"available for use.");
					
					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_local_bme280:
			case gui_cmd_add_local_bmp280:
			case gui_cmd_add_local_bme680:
			case gui_cmd_add_local_scd4x:
			case gui_cmd_add_local_ahtx0:
			case gui_cmd_add_local_aht20_bmp280: {

				uint8_t local_type = LOCAL_CHANNEL_TYPE_I2C_BME280;
				const char *sensor_name = "BME280";
				
				switch (pending_gui_command.gui_command) {
					case gui_cmd_add_local_bmp280:
						local_type = LOCAL_CHANNEL_TYPE_I2C_BMP280; 
						sensor_name = "BMP280";
						break;
					case gui_cmd_add_local_bme680:
						local_type = LOCAL_CHANNEL_TYPE_I2C_BME680;
						sensor_name = "BME680";
						break;
					case gui_cmd_add_local_scd4x:
						local_type = LOCAL_CHANNEL_TYPE_I2C_SCD4X;
						sensor_name = "SCD4x";
						break;
					case gui_cmd_add_local_ahtx0:
						local_type = LOCAL_CHANNEL_TYPE_I2C_AHTX0;
						sensor_name = "AHT10/AHT20";
						break;
					case gui_cmd_add_local_aht20_bmp280:
						local_type = LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280;
						sensor_name = "AHT20+BMP280";
						break;
					default: break;
				}

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					local_type, 0);
				
				char status_buffer[160];

				if (new_channel_slot >= 0) {
					
					snprintf(
					  status_buffer, sizeof(status_buffer), "The local %s sensor "
					  "has been successfully added. Set its pins%s in the first "
						"channel.", sensor_name,
						(local_type == LOCAL_CHANNEL_TYPE_I2C_AHTX0) ? "" : 
						" and address");
					ESPUI.updateLabel(lah_status_label, status_buffer);
					
					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				} else {

					snprintf(
					  status_buffer, sizeof(status_buffer), "The local %s sensor "
					  "can't be added: no free channel%s", sensor_name,
						(local_type == LOCAL_CHANNEL_TYPE_I2C_AHTX0) ? "." :
						"s, or all 16 local sensor groups are used.");
					ESPUI.updateLabel(lah_status_label, status_buffer);
				}
			} break;


			case gui_cmd_add_local_adc: {
				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_GPIO_ADC, 0);
				
				if (new_channel_slot >= 0) {
					ESPUI.updateLabel(
						lah_status_label, 
						"The local ADC sensor has been successfully added and is "
						"available for use.");
					
					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_local_pwm: {
				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_GPIO_PWM, 0);

				if (new_channel_slot >= 0) {
					ESPUI.updateLabel(
						lah_status_label,
						"The local PWM controller has been successfully added and is "
						"available for use.");

					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_virtual_binary:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_VIRTUAL_BINARY, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local virtual binary has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_remote_relay:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_REMOTE_RELAY, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local remote relay has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_remote_thermometer:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_REMOTE_THERMOMETER, 
						CONNECTED_THERMOMETERS_FNC_AVG);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local remote thermometer has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


#if Z2S_ENABLE_SUPLAN
			case gui_cmd_add_suplan_remote: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE,
					Supla::Z2S_SupLanRemote::SOURCE_LAN);

				if (new_channel_slot >= 0) {

					ESPUI.updateLabel(
						lah_status_label, Z2S_suplanRunning() ?
						"The remote SUPLA channel has been added. Select it above and "
						"enter its Cloud ID." :
						"The remote SUPLA channel has been added. It works only with "
						"SupLAN on (Gateway tab).");

					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;
#endif


			case gui_cmd_add_virtual_hvac:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_VIRTUAL_HVAC, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local virtual HVAC has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_virtual_thermhygrometer:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local virtual thermhygrometer has been successfully added and"
						  " is available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_virtual_gpm:
				{

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_VIRTUAL_GPM, 0);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  lah_status_label,
						  "The local virtual GPM has been successfully added and"
						  " is available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				}
				break;


			case gui_cmd_add_calculated_thermometer: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_CALC_THERMOMETER, 
					CALCULATED_THERMOMETER_FUNC_DEW_POINT);

				if (new_channel_slot >= 0) {

					ESPUI.updateLabel(
					  lah_status_label,
					  "The local calculated thermometer has been successfully added and"
					  " is available for use.");

					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_calculated_gpm: {

				int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					LOCAL_CHANNEL_TYPE_CALC_GPM, 
					CALCULATED_GPM_FUNC_VPD);

				if (new_channel_slot >= 0) {

					ESPUI.updateLabel(
						lah_status_label,
						"The local calculated GPM has been successfully added and"
						" is available for use.");

					addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
				}
			} break;


			case gui_cmd_add_switchbot_1x:
			case gui_cmd_add_switchbot_2x:
				{

					local_func = (pending_gui_command.gui_command == gui_cmd_add_switchbot_1x) ? 0 : 1;

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_SWITCHBOT, local_func);

					if (new_channel_slot >= 0) {

						ESPUI.updateLabel(
						  sb_status_label,
						  "The Switchbot object has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				} break;

			
				case gui_cmd_add_http_binary: {

					int16_t new_channel_slot = addZ2SDeviceLocalActionHandler(
					  LOCAL_CHANNEL_TYPE_HTTP_BINARY, 0);

					if (new_channel_slot >= 0) {
						
						ESPUI.updateLabel(
						  lah_status_label,
						  "The local HTTP binary has been successfully added and is "
						  "available for use.");

						addGUICommand(gui_cmd_sort_channels_selectors, new_channel_slot);
					}
				} break;


			case gui_cmd_remove_local_channel:
				{

					removeChannelCallbackCmd();
				}
				break;


			case gui_cmd_save_switchbot_data:
				{

					int16_t channel_slot =
					  ESPUI.getControl(sb_channel_selector)->getValueInt();

					if (channel_slot >= 0) {

						channel_extended_data_sb_t channel_extended_data_sb = {};

						strncpy(
						  channel_extended_data_sb.ble_mac_address,
						  ESPUI.getControl(sb_device_id_text)->getValueCstr(),
						  sizeof(channel_extended_data_sb.ble_mac_address));

						channel_extended_data_sb.token_size = strlen(
						  ESPUI.getControl(sb_token_text)->getValueCstr());
						strncpy(
						  channel_extended_data_sb.token,
						  ESPUI.getControl(sb_token_text)->getValueCstr(),
						  sizeof(channel_extended_data_sb.token));

						channel_extended_data_sb.json_payload_size = strlen(
						  ESPUI.getControl(sb_json_payload_text)->getValueCstr());
						strncpy(
						  channel_extended_data_sb.json_payload,
						  ESPUI.getControl(sb_json_payload_text)->getValueCstr(),
						  sizeof(channel_extended_data_sb.json_payload));

						channel_extended_data_sb.json_payload_2_size = strlen(
						  ESPUI.getControl(sb_json_payload_2_text)->getValueCstr());
						strncpy(
						  channel_extended_data_sb.json_payload_2,
						  ESPUI.getControl(sb_json_payload_2_text)->getValueCstr(),
						  sizeof(channel_extended_data_sb.json_payload_2));

						auto sbInstance = Z2S_Core::getSwitchBotRelayInstance(
							channel_slot);

						if (sbInstance) {

							sbInstance->saveChannelExtendedData(
						  	CHANNEL_EXTENDED_DATA_TYPE_SB, 
								(uint8_t *)&channel_extended_data_sb);
							sbInstance->updateSwitchBotData(
							  channel_extended_data_sb, SB_UPDATE_DATA_LOAD_DIR);
						}
					}
				}
				break;


			case gui_cmd_ir_device_callback: {
				irDeviceSelectorCmd(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_build_ir_codes_table: {
				buildIrCodesTableJsonPayload(
				  ir_codes_table_label, pending_gui_command.gui_command_value);
				enableIrTable(true);
				updateIrCodeButtons();
			} break;


			case gui_cmd_edit_ir_codes_table: {
				sendIrCodeRowEdit(
				  ir_codes_table_label, pending_gui_command.gui_command_value);
				enableIrTable(true);
				updateIrCodeButtons();
			} break;


			case gui_cmd_learn_ir_code: {
				int32_t val = pending_gui_command.gui_command_value;
				if (val >= 0) {
					Z2S_Device *dev = Z2S_Device::getZ2SDeviceByDeviceIndex(val);
					if (dev) {
						startLearnIRCode(dev->getDeviceShortAddress(), 1);
					}
				} else {
					int32_t cancel_dev_idx = (-val) - 1;
					Z2S_Device *dev = Z2S_Device::getZ2SDeviceByDeviceIndex(cancel_dev_idx);
					if (dev) {
						cancelLearnIRCode(dev->getDeviceShortAddress(), 1);
					}
				}
			} break;

			case gui_cmd_ir_code_learned: {
				if (!ir_code_learning_gui_active) {
					break; // Ignore late packet if user already cancelled
				}
				ir_code_learning_gui_active = false;

				// Automatically open NEW_IR_CODE if in VIEW mode, or fill textarea directly!
				if (current_ir_gui_state == VIEW_IR_CODE && current_ir_device_id >= 0) {
					new_ir_code_id = irCodesStorage.findFreeIndex();
					if (new_ir_code_id >= 0) {
						current_ir_gui_state = NEW_IR_CODE;
						enableIrCodeDetails(true);
						enableIrTable(false);
					}
				}
				updateIrCodeButtons();
				ESPUI.updateText(ir_code_base64_text, getLearnedIrCodeBase64());
				ESPUI.updateLabel(
				  ir_code_state_label,
				  "IR code received & decoded! Enter a name and click SAVE CODE.");
			} break;

			case gui_cmd_send_ir_code: {
				z2s_ir_code_t ir_code = {};
				Z2S_Device *dev = Z2S_Device::getZ2SDeviceByDeviceIndex(current_ir_device_id);
				if (dev && irCodesStorage.load(pending_gui_command.gui_command_value, ir_code)) {
					
					sendLearnedIRCode(
					  dev->getDeviceShortAddress(), 1, ir_code.ir_code_base64);
					ESPUI.updateLabel(ir_code_state_label, "IR code transmission started!");
				}
			} break;


			case gui_cmd_delete_ir_code: {
				
				z2s_ir_code_t ir_code = {};
        bool loaded = irCodesStorage.load(current_ir_code_id, ir_code);
        
        if (loaded && irCodesStorage.remove(current_ir_code_id)) {
          // Find next available code or reset selection
          int16_t next_code = irCodesStorage.findNext(0);
          if (next_code >= 0) {
            current_ir_code_id = next_code;
            current_ir_code_counter = irCodesStorage.getCounter(next_code);
          } else {
            current_ir_code_id = -1;
            current_ir_code_counter = -1;
            enableIrCodeDetails(false);
          }

          buildIrCodesTableJsonPayload(ir_codes_table_label, 0);
          updateIrCodeButtons();
          ESPUI.updateLabel(ir_code_state_label, "IR code deleted successfully!");
        } else {
          ESPUI.updateLabel(ir_code_state_label, "Failed to delete IR code!");
        }
			} break;


			case gui_cmd_pushover_message_callback: {

				pushoverMessagesCallbackMain(
				  pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_build_pushover_messages_table: {

				buildPushoverMessagesTableJsonPayload(
				  pushover_messages_table_label,
				  pending_gui_command.gui_command_value);
				enablePushoverTable(true);
				updatePushoverMessageButtons();
			} break;


			case gui_cmd_edit_pushover_messages_table: {

				sendPushoverMessageRowEdit(
				  pushover_messages_table_label,
				  pending_gui_command.gui_command_value);
				enablePushoverTable(true);
				updatePushoverMessageButtons();
			} break;


			case gui_cmd_get_zbdevice_query_callback: {

				getZigbeeDeviceQueryMain(pending_gui_command.gui_command_value);
			} break;


			case gui_cmd_start_device_ota_callback: {

				startDeviceOTAMain();
			} break;

			case gui_cmd_zigbee_network_open: {

				if (pairing_mode_switcher < 0xFFFF)
					ESPUI.updateNumber(
					  pairing_mode_switcher,
					  pending_gui_command.gui_command_value ? 1 : 0);
			} break;

			case gui_cmd_tuya_payload_received: {

				char payload_text[sizeof(s_tuya_payload_text)];

				portENTER_CRITICAL(&s_tuya_payload_mux);
				memcpy(payload_text, s_tuya_payload_text, sizeof(payload_text));
				portEXIT_CRITICAL(&s_tuya_payload_mux);
				payload_text[sizeof(payload_text) - 1] = '\0';

				if (current_Tuya_payload_label)
					updateLabel_P(current_Tuya_payload_label, payload_text);
			} break;
		}
	}
	ESPUI.loop();
	Z2S_loopLinkWebGUI();

#if Z2S_ENABLE_LUA
  Z2S_loopLuaWebGUI();
#endif
}

/*****************************************************************************/

void enterWifiDetailsCallback(BasicControl *sender, int type, void *param) {

	if ((type == B_UP) && data_ready) {

		auto cfg = Supla::Storage::ConfigInstance();

		if (cfg) {

			cfg->setWiFiSSID(ESPUI.getControl(wifi_ssid_text)->getValueCstr());
			cfg->setWiFiPassword(ESPUI.getControl(wifi_pass_text)->getValueCstr());
			cfg->setSuplaServer(ESPUI.getControl(Supla_server)->getValueCstr());
			cfg->setEmail(ESPUI.getControl(Supla_email)->getValueCstr());
			cfg->setUInt8(
			  "security_level",
			  ESPUI.getControl(
			         Supla_skip_certificate_switcher)
			        ->getValueInt()
			      > 0
			    ? 2
			    : 0);

			cfg->commit();
			if ((uint32_t)param == GUI_CB_RESTART_FLAG) SuplaDevice.softRestart();
		}
	}
}

/*****************************************************************************/

void textCallback(BasicControl *sender, int type, void *param) {

	if ((ESPUI.getControl(wifi_ssid_text)->getValue().length() > 0) && 
			(ESPUI.getControl(wifi_pass_text)->getValue().length() > 0) && 
			(ESPUI.getControl(Supla_server)->getValue().length() > 0) && 
			(ESPUI.getControl(Supla_email)->getValue().length() > 0)) {

		ESPUI.updateLabel(save_label, "Data complete. Press Save");
		data_ready = true;
	} 
	else {

		ESPUI.updateLabel(save_label, "Data incomplete!");
		data_ready = false;
	}
}

/*****************************************************************************/

void generalCallback(BasicControl *sender, int type, void *param) {

	/*Serial.print("CB: id(");
	Serial.print(sender->GetId());
	Serial.print(") Type(");
	Serial.print(type);
	Serial.print(") '");
	Serial.print(sender->label);
	Serial.print("' = ");*/
	//Serial.println(sender->getValue());
}

/*****************************************************************************/

void hiddenNumberCallback(BasicControl *sender, int type, void *param) {

  int32_t raw_val = sender->getValueInt();
  if (raw_val < 0) {
    return;
  }

  if (raw_val & 0x4000) {
    uint16_t row_idx = raw_val & 0x3FFF;
    current_ir_code_id = irCodesStorage.getPosition(row_idx + 1);
    current_ir_code_counter = (current_ir_code_id >= 0)
      ? irCodesStorage.getCounter(current_ir_code_id)
      : -1;

    updateIrCodeButtons();

    log_i(
      "current_ir_code_id %d, current_ir_code_counter %d",
      current_ir_code_id, current_ir_code_counter);
    return;
  }

  if (raw_val & 0x2000) {
    uint16_t row_idx = raw_val & 0x1FFF;
    current_message_id = Z2S_getPushoverMessagePosition(row_idx + 1);
    current_message_counter = (current_message_id >= 0)
      ? Z2S_getPushoverMessageCounter(current_message_id)
      : -1;

    updatePushoverMessageButtons();

    log_i(
      "current_message_id %d, current_message_counter %d",
      current_message_id, current_message_counter);
    return;
  }

  current_action_id = Z2S_getActionPosition(raw_val + 1);
  current_action_counter = (current_action_id >= 0)
    ? Z2S_getActionCounter(current_action_id)
    : -1;

  updateActionButtons();

  log_i(
    "current_action_id %d, current_action_counter %d",
    current_action_id, current_action_counter);
}

/*****************************************************************************/

void onZigbeeTabCallback(BasicControl *sender, int type, void *param) {

	ESPUI.updateNumber(pairing_mode_switcher, Zigbee.isNetworkOpen() ? 1 : 0);
}

/*****************************************************************************/

void onChannelsTabCallback(BasicControl *sender, int type, void *param) {
}

/*****************************************************************************/

void generalMinMaxCallback(BasicControl *sender, int type, void *param) {

	Serial.print("CB: id(");
	Serial.print(sender->GetId());
	if (sender->getValueInt() < 0)
		ESPUI.updateNumber(sender->GetId(), 0);

	uint32_t max_value = (uint32_t)param;

	if (sender->getValueInt() > max_value)
		ESPUI.updateNumber(sender->GetId(), max_value);
}

/*****************************************************************************/

void endpointCallback(BasicControl *sender, int type, void *param) {

	Serial.print("CB: id(");
	Serial.print(sender->GetId());
	if (sender->getValueInt() < 1)
		ESPUI.updateNumber(sender->GetId(), 1);
	if (sender->getValueInt() > 255)
		ESPUI.updateNumber(sender->GetId(), 255);
}

/*****************************************************************************/

void enableDeviceControls(bool enable) {

	if (enable == bool(controls_enabled_flags & DEVICES_CONTROLS_ENABLED_FLAG))
  return;

	updateLabel_C(zb_device_info_label, three_dots_str);
	enableControlStyle(zb_device_info_label, enable);

	ESPUI.updateText(device_name_text, empty_str);

	ESPUI.updateNumber(battery_voltage_min_number, 0);
	ESPUI.updateNumber(battery_voltage_max_number, 0);

	enableControlStyle(device_name_text, enable);
	enableControlStyle(device_name_save_button, enable);


	enableControlStyle(battery_panel_label, enable);
	enableControlStyle(battery_voltage_min_number, enable);
	enableControlStyle(battery_voltage_min_save_button, enable);
	enableControlStyle(battery_voltage_max_number, enable);
	enableControlStyle(battery_voltage_max_save_button, enable);
	enableControlStyle(disable_battery_percentage_msg_switcher, enable);
	enableControlStyle(disable_battery_voltage_msg_switcher, enable);

	updateLabel_C(rssilabel, three_dots_str);

	enableControlStyle(getswbuild_button, enable);
	enableControlStyle(getrssi_button, enable);

	enableControlStyle(remove_device_and_channels_button, enable);
	enableControlStyle(remove_all_devices_button, true);
	enableControlStyle(start_zigbee_ota_button, enable);

	enable ? controls_enabled_flags |= DEVICES_CONTROLS_ENABLED_FLAG : 
		controls_enabled_flags &= ~DEVICES_CONTROLS_ENABLED_FLAG;
}

/*****************************************************************************/

void enableClustersAttributesControls(bool enable) {

	if (enable == bool(controls_enabled_flags & 
			CLUSTERS_ATTRIBUTES_CONTROLS_ENABLED_FLAG))
  return;

	updateLabel_P(
	  clusters_attributes_table[clusters_attributes_device_info_label],
	  three_dots_str);

	updateLabel_C(
	  clusters_attributes_table[device_read_attribute_label], three_dots_str);
	updateLabel_C(
	  clusters_attributes_table[device_Tuya_payload_label], three_dots_str);

	ESPUI.updateSelect(clusters_attributes_table[device_cluster_selector], -1);
	ESPUI.updateSelect(
	  clusters_attributes_table[device_attribute_id_selector], -1);
	ESPUI.updateSelect(
	  clusters_attributes_table[device_attribute_value_selector], -1);
	ESPUI.updateSelect(
	  clusters_attributes_table[device_attribute_type_selector], -1);

	ESPUI.updateNumber(clusters_attributes_table[device_endpoint_number], 1);
	ESPUI.updateNumber(
	  clusters_attributes_table[device_attribute_size_number], 0);
	ESPUI.updateNumber(clusters_attributes_table[device_config_min_number], 0);
	ESPUI.updateNumber(clusters_attributes_table[device_config_max_number], 0);
	ESPUI.updateNumber(clusters_attributes_table[device_config_delta_number], 0);

	ESPUI.updateText(
	  clusters_attributes_table[device_attribute_id_text], "0");

	for (uint8_t i = device_endpoint_number; i < device_last_enum_position; i++)
		enableControlStyle(clusters_attributes_table[i], enable);

	enable ? controls_enabled_flags |= CLUSTERS_ATTRIBUTES_CONTROLS_ENABLED_FLAG : 
		controls_enabled_flags &= ~CLUSTERS_ATTRIBUTES_CONTROLS_ENABLED_FLAG;
}

/*****************************************************************************/

void updateDeviceInfoLabel(uint8_t device_index) {

  Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_index);

  if (device == nullptr) {

    enableDeviceControls(false);
    return;
  }

  enableDeviceControls(true);

  Z2S_LOCAL_BUF(char, general_purpose_gui_buffer, 1024,768);
  char ieee_addr_str[24] = {};
  uint8_t *ieee_addr = device->getDeviceIeeeAddress();

  snprintf_P(
    ieee_addr_str, 24, "%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X",
    ieee_addr[7], ieee_addr[6], ieee_addr[5], ieee_addr[4],
    ieee_addr[3], ieee_addr[2], ieee_addr[1], ieee_addr[0]);

  snprintf_P(
    general_purpose_gui_buffer, 768,
    "<b><i><style=color:white;background-color:unset;>Slot#</b></i> %02u "
    "<b>| <i>Manufacturer name<style=;></i></b> %s "
    "<b>| <i>model ID</b></i> %s <b>| <i>Z2S model</b></i> %s [0x%04X]<br>"
    "<b><i>IEEE address</b></i> %s <b>| <i>Short address</b></i> 0x%04X "
    "<b>| <i>Power source</b></i> 0x%02X<br>"
    "<b><i>Battery percentage</b></i> %u <b>| <i>Last seen (ms)</b></i> %lu "
    "Last RSSI</b></i> %d<br><b><i>Device flags</b></i> 0x%08X <b>| <i>ud(1)"
    "</b></i> 0x%08X <b>| <i>ud(2)</b></i> 0x%08X<br>",
    device_index,
    device->getManufacturerName(),
    device->getModelName(),
    getZ2SDeviceDescName(device->getDeviceDescId()),
    device->getDeviceDescId(),
    ieee_addr_str,
    device->getDeviceShortAddress(),
    device->getPowerSource(),
    device->getBatteryPercentage(),
    device->getLastSeenMs(),
    device->getRssi(),
    device->getUserDataFlags(),
    device->getUserData1(),
    device->getUserData2());

  log_i(
    "value = %s, length = %u", general_purpose_gui_buffer,
    strlen(general_purpose_gui_buffer));

  updateLabel_P(zb_device_info_label, general_purpose_gui_buffer);

  ESPUI.updateText(device_name_text, device->getDeviceLocalName());

  ESPUI.updateNumber(
    battery_voltage_min_number, device->getBatteryVoltageMin());

  ESPUI.updateNumber(
    battery_voltage_max_number, device->getBatteryVoltageMax());

  ESPUI.updateNumber(
    disable_battery_percentage_msg_switcher,
    device->checkDeviceUserDataFlags(
      ZBD_USER_DATA_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG) ? 1 : 0);

  ESPUI.updateNumber(
    disable_battery_voltage_msg_switcher,
    device->checkDeviceUserDataFlags(
      ZBD_USER_DATA_FLAG_DISABLE_BATTERY_VOLTAGE_MSG) ? 1 : 0);
}
/*****************************************************************************/

void selectGuiModeCallback(BasicControl *sender, int type, void *param) {

	if ((sender->getValueInt() < 0) || (sender->getValueInt() >= gui_modes_number)) {

		return;
	} else {

		if (Supla::Storage::ConfigInstance()->setInt8(Z2S_ENABLE_GUI_ON_START_V2,
		                                              sender->getValueInt()))
			Supla::Storage::ConfigInstance()->commit();
	}
}

/*****************************************************************************/

#if Z2S_ENABLE_LUA
void switchLuaEnabledCallback(BasicControl *sender, int type, void *param) {

	(void)type; (void)param;
	Z2S_LuaEngine::instance().setEnabled(sender->getValueInt() == 1);
}
#endif

#if Z2S_ENABLE_SUPLAN
void switchSuplanCallback(BasicControl *sender, int type, void *param) {

	(void)type; (void)param;
	Z2S_suplanSetEnabled(sender->getValueInt() == 1);
}
#endif

void switchGUIBuildFlagCallback(BasicControl *sender, int type, void *param) {

	int32_t build_flag_bit = (int32_t)param;

	bool set_flag = (sender->getValueInt() == 1);

	if (set_flag)
		_gui_build_flags = _gui_build_flags | (1 << build_flag_bit);
	else
		_gui_build_flags = _gui_build_flags & (~(1 << build_flag_bit));

	_gui_build_flags = _gui_build_flags | (1 << 0);  //Gateway

	log_i(
	  "build_flag_bit %u, set_flag %u, Z2S_GUI_BUILD_FLAGS_V2 0x%04X",
	  build_flag_bit, set_flag, _gui_build_flags);

	if (Supla::Storage::ConfigInstance()->setUInt32(
	      Z2S_GUI_BUILD_FLAGS_V2, _gui_build_flags))
		Supla::Storage::ConfigInstance()->commit();
	else
		log_e("error writing Z2S_GUI_BUILD_FLAGS_V2");
}

/*****************************************************************************/

void deviceSelectorCallback(BasicControl *sender, int type, void *param) {

	int sender_value = type;

	if (sender)
		sender_value = sender->getValueInt();

	addGUICommand(gui_cmd_update_zbdevice_info, sender_value);
}

/*****************************************************************************/

void clustersattributesdeviceSelectorCallback(
  BasicControl *sender, int type, void *param) {

	char general_purpose_gui_buffer[128];

	int sender_value = type;

	if (sender)
		sender_value = sender->getValueInt();

	if ((sender_value < 0) || (sender_value >= Z2S_DEVICES_MAX_NUMBER)) {
		
		if (!(controls_enabled_flags & 
					CLUSTERS_ATTRIBUTES_CONTROLS_ENABLED_FLAG)) {
			return;
		}
		enableClustersAttributesControls(false);
		addGUICommand(gui_cmd_cluster_callback);

	} else {

		enableClustersAttributesControls(true);

		uint8_t device_slot = sender_value;

		Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(
			device_slot);

		if (z2s_device) {
			snprintf_P(
			  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
			  "<b><i>Manufacturer name</i></b> %s <b>| <i>model ID</b></i> %s",
			  z2s_device->getManufacturerName(), z2s_device->getModelName());

			updateLabel_P(
			  clusters_attributes_table[clusters_attributes_device_info_label],
			  general_purpose_gui_buffer);
		}
		addGUICommand(gui_cmd_cluster_callback);
	}
}

/*****************************************************************************/

void enableLAHPanel(bool enable) {

	/*for (uint8_t i = 0; i < 15; i++)
		enableControlStyle(lah_panel + i, enable);*/
}

/*****************************************************************************/

void enableChannelControls(bool enable) {

	if (enable == bool(controls_enabled_flags & CHANNELS_CONTROLS_ENABLED_FLAG))
  return;

	updateLabel_C(zb_channel_info_label, three_dots_str);
	ESPUI.updateText(channel_name_text, empty_str);

	ESPUI.updateNumber(param_1_text, 0);
	ESPUI.updateNumber(param_2_text, 0);
	ESPUI.updateNumber(param_3_number, 0);
	ESPUI.updateNumber(param_4_number, 0);
	ESPUI.updateNumber(keepalive_number, 0);
	ESPUI.updateNumber(timeout_number, 0);
	ESPUI.updateNumber(refresh_number, 0);
	ESPUI.updateNumber(disable_channel_notifications_switcher, 0);
	ESPUI.updateNumber(trv_auto_to_schedule_switcher, 0);
	ESPUI.updateNumber(trv_auto_to_schedule_manual_switcher, 0);
	ESPUI.updateNumber(trv_fixed_calibration_switcher, 0);
	ESPUI.updateNumber(trv_cooperative_childlock_switcher, 0);
	ESPUI.updateNumber(set_sorwns_on_start_switcher, 0);
	ESPUI.updateNumber(enable_resend_temperature_switcher, 0);
	ESPUI.updateNumber(skip_subdevice_registation_switcher, 0);
	ESPUI.updateNumber(em_sw_reverse_energy_switcher, 0);
	ESPUI.updateNumber(rgbcct_invert_ct_switcher, 0);
	ESPUI.updateNumber(rgbcct_dim_stops_at_min_switcher, 0);
	ESPUI.updateSelect(local_channel_function_selector, -1);

	enableControlStyle(channel_name_text, enable);
	enableControlStyle(channel_name_save_button, enable);
	enableControlStyle(disable_channel_notifications_switcher, enable);
	enableControlStyle(trv_auto_to_schedule_switcher, enable);
	enableControlStyle(trv_auto_to_schedule_manual_switcher, enable);
	enableControlStyle(trv_fixed_calibration_switcher, enable);
	enableControlStyle(trv_cooperative_childlock_switcher, enable);
	enableControlStyle(set_sorwns_on_start_switcher, enable);
	enableControlStyle(enable_resend_temperature_switcher, enable);
	enableControlStyle(skip_subdevice_registation_switcher, enable);
	enableControlStyle(em_sw_reverse_energy_switcher, enable);
	enableControlStyle(rgbcct_invert_ct_switcher, enable);
	enableControlStyle(rgbcct_dim_stops_at_min_switcher, enable);
	enableControlStyle(param_1_text, enable);
	enableControlStyle(param_2_text, enable);
	enableControlStyle(param_3_number, enable);
	enableControlStyle(param_4_number, enable);
	enableControlStyle(param_1_save_button, enable);
	enableControlStyle(param_2_save_button, enable);
	enableControlStyle(param_3_save_button, enable);
	enableControlStyle(param_4_save_button, enable);
	enableControlStyle(keepalive_number, enable);
	enableControlStyle(keepalive_save_button, enable);
	enableControlStyle(timeout_number, enable);
	enableControlStyle(timeout_save_button, enable);
	enableControlStyle(refresh_number, enable);
	enableControlStyle(refresh_save_button, enable);
	enableControlStyle(remove_channel_button, enable);
	//enableControlStyle(remove_all_channels_button, enable);
	enableControlStyle(zb_channel_timings_label, enable);
	enableControlStyle(zb_channel_flags_label, enable);
	enableControlStyle(zb_channel_params_label, enable);
	enableControlStyle(local_channel_function_selector, enable);

	enable ? controls_enabled_flags |= CHANNELS_CONTROLS_ENABLED_FLAG : 
		controls_enabled_flags &= ~CHANNELS_CONTROLS_ENABLED_FLAG;
}

/*****************************************************************************/

void enableChannelTimings(uint8_t timings_mask) {

	if (timings_mask & 1)
		enableControlStyle(keepalive_number, true);
	else {
		ESPUI.updateNumber(keepalive_number, 0);
		enableControlStyle(keepalive_number, false);
	}

	if (timings_mask & 2)
		enableControlStyle(timeout_number, true);
	else {
		ESPUI.updateNumber(timeout_number, 0);
		enableControlStyle(timeout_number, false);
	}

	if (timings_mask & 4)
		enableControlStyle(refresh_number, true);
	else {
		ESPUI.updateNumber(refresh_number, 0);
		enableControlStyle(refresh_number, false);
	}

	if (timings_mask == 0)
		enableControlStyle(zb_channel_timings_label, false);
	else
		enableControlStyle(zb_channel_timings_label, true);
}

/*****************************************************************************/

void enableChannelFlags(uint8_t flags_mask) {

	if (flags_mask & 1)
		enableControlStyle(disable_channel_notifications_switcher, true);
	else {
		ESPUI.updateNumber(disable_channel_notifications_switcher, 0);
		enableControlStyle(disable_channel_notifications_switcher, false);
	}

	if (flags_mask & 2) {

		enableControlStyle(trv_auto_to_schedule_switcher, true);
		enableControlStyle(trv_auto_to_schedule_manual_switcher, true);
		enableControlStyle(trv_fixed_calibration_switcher, true);
		enableControlStyle(trv_cooperative_childlock_switcher, true);

	} else {

		ESPUI.updateNumber(trv_auto_to_schedule_switcher, 0);
		enableControlStyle(trv_auto_to_schedule_switcher, false);

		ESPUI.updateNumber(trv_auto_to_schedule_manual_switcher, 0);
		enableControlStyle(trv_auto_to_schedule_manual_switcher, false);

		ESPUI.updateNumber(trv_fixed_calibration_switcher, 0);
		enableControlStyle(trv_fixed_calibration_switcher, false);

		ESPUI.updateNumber(trv_cooperative_childlock_switcher, 0);
		enableControlStyle(trv_cooperative_childlock_switcher, false);
	}

	if (flags_mask & 4)
		enableControlStyle(set_sorwns_on_start_switcher, true);
	else {
		ESPUI.updateNumber(set_sorwns_on_start_switcher, 0);
		enableControlStyle(set_sorwns_on_start_switcher, false);
	}

	if (flags_mask & 8)
		enableControlStyle(
		  enable_resend_temperature_switcher, true);
	else {
		ESPUI.updateNumber(enable_resend_temperature_switcher, 0);
		enableControlStyle(enable_resend_temperature_switcher, false);
	}

	if (flags_mask & 16)
		enableControlStyle(
		  skip_subdevice_registation_switcher, true);
	else {
		ESPUI.updateNumber(skip_subdevice_registation_switcher, 0);
		enableControlStyle(skip_subdevice_registation_switcher, false);
	}

	if (flags_mask & 32)
  	enableControlStyle(em_sw_reverse_energy_switcher, true);
	else {
  	ESPUI.updateNumber(em_sw_reverse_energy_switcher, 0);
  	enableControlStyle(em_sw_reverse_energy_switcher, false);
	}

	if (flags_mask & 64)
		enableControlStyle(rgbcct_invert_ct_switcher, true);
	else {
		ESPUI.updateNumber(rgbcct_invert_ct_switcher, 0);
		enableControlStyle(rgbcct_invert_ct_switcher, false);
	}

	// last free bit of the uint8_t mask - widen it for further switches
	if (flags_mask & 128)
		enableControlStyle(rgbcct_dim_stops_at_min_switcher, true);
	else {
		ESPUI.updateNumber(rgbcct_dim_stops_at_min_switcher, 0);
		enableControlStyle(rgbcct_dim_stops_at_min_switcher, false);
	}

	if (flags_mask == 0)
		enableControlStyle(zb_channel_flags_label, false);
	else
		enableControlStyle(zb_channel_flags_label, true);
}

/*****************************************************************************/

void enableChannelParams(uint8_t params_mask) {


	if (params_mask & 1) {

		enableControlStyle(param_1_text, true);
		enableControlStyle(param_1_save_button, true);
	} else {

		ESPUI.updateNumber(param_1_text, 0);
		char *working_str_ptr =
		  "&#10023; PARAM(1) - currently not used &#10023;";
		ESPUI.updateControlLabel(param_1_text, working_str_ptr);
		enableControlStyle(param_1_text, false);
		enableControlStyle(param_1_save_button, false);
	}

	if (params_mask & 2) {

		enableControlStyle(param_2_text, true);
		enableControlStyle(param_2_save_button, true);

	} else {

		ESPUI.updateNumber(param_2_text, 0);
		char *working_str_ptr =
		  "&#10023; PARAM(2) - currently not used &#10023;";
		ESPUI.updateControlLabel(param_2_text, working_str_ptr);
		enableControlStyle(param_2_text, false);
		enableControlStyle(param_2_save_button, false);
	}

	if (params_mask & 4) {

		enableControlStyle(param_3_number, true);
		enableControlStyle(param_3_save_button, true);

	} else {

		ESPUI.updateNumber(param_3_number, 0);
		char *working_str_ptr =
		  "&#10023; PARAM(3) - currently not used &#10023;";
		ESPUI.updateControlLabel(param_3_number, working_str_ptr);
		enableControlStyle(param_3_number, false);
		enableControlStyle(param_3_save_button, false);
	}

	if (params_mask & 8) {

		enableControlStyle(param_4_number, true);
		enableControlStyle(param_4_save_button, true);

	} else {

		ESPUI.updateNumber(param_4_number, 0);
		char *working_str_ptr =
		  "&#10023; PARAM(4) - currently not used &#10023;";
		ESPUI.updateControlLabel(param_4_number, working_str_ptr);
		enableControlStyle(param_4_number, false);
		enableControlStyle(param_4_save_button, false);
	}

	if (params_mask == 0)
		enableControlStyle(zb_channel_params_label, false);
	else
		enableControlStyle(zb_channel_params_label, true);
}

/*****************************************************************************/

void fillRemoteAddressData(uint8_t channel_slot) {

	Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);
	if (!z2s_core) {
		return;
	}

	char addr_buf[64] = {}; 

	uint8_t remote_address_type = z2s_core->checkChannelUserDataFlags(
		USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS) ? REMOTE_ADDRESS_TYPE_MDNS
	  : REMOTE_ADDRESS_TYPE_IP4;

	if (remote_address_type == REMOTE_ADDRESS_TYPE_IP4) {

		IPAddress ip(z2s_core->getRemoteIPAddress());
		snprintf(
			addr_buf, sizeof(addr_buf), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);

		ESPUI.updateText(param_1_text, addr_buf);
		ESPUI.updateNumber(param_2_text, z2s_core->getSuplaRemoteChannel());
	} 
	else if (remote_address_type == REMOTE_ADDRESS_TYPE_MDNS) {

		snprintf(addr_buf, sizeof(addr_buf), "mdns://%s", z2s_core->getMDNSName());

		ESPUI.updateText(param_1_text, addr_buf);
		ESPUI.updateNumber(param_2_text, z2s_core->getSuplaRemoteChannel());
	}
}

/*****************************************************************************/

void updateResendTemperatureControls(Z2S_Core *z2s_core, bool source_channel) {

	uint8_t enable_resend_temperature_flag = z2s_core->checkChannelUserDataFlags(
		USER_DATA_FLAG_ENABLE_RESEND_TEMPERATURE) ? 1 : 0;

	ESPUI.updateNumber(
	  enable_resend_temperature_switcher, enable_resend_temperature_flag);

	if (enable_resend_temperature_flag) {

		if (source_channel)
			enableChannelParams(7);
		else
			enableChannelParams(3);

		log_i(
		  "remote address type = %s", z2s_core->checkChannelUserDataFlags(
		  USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS) ? "MDNS" : "IP4");

		fillRemoteAddressData(z2s_core->getZ2SChannelIndex());

		ESPUI.updateControlLabel(param_1_text, dest_thermometer_address_desc);
		ESPUI.updateControlLabel(param_2_text, dest_thermometer_channel_desc);
	} else {

		if (source_channel)
			enableChannelParams(4);
		else
			enableChannelParams(0);
	}

	if (source_channel) {

		ESPUI.updateControlLabel(param_3_number, src_thermometer_channel_desc);
		ESPUI.updateNumber(param_3_number, z2s_core->getSourceChannel());
	}
}

/*****************************************************************************/

// Zigbee light channels (old dimmer channels and RGB/RGBCCT channels) are all
// Z2S_RGBCCTInterface; local GPIO PWM dimmers are not
Supla::Control::Z2S_RGBCCTInterface *getZ2SLightElement(Z2S_Core *z2s_core) {

	if (!z2s_core || (z2s_core->getZ2SLocalChannelType() != 0))
		return nullptr;

	switch (z2s_core->getZ2SChannelType()) {

		case SUPLA_CHANNELTYPE_DIMMER:
		case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
		case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:

			return static_cast<Supla::Control::Z2S_RGBCCTInterface *>(
				z2s_core->getZ2SElementPtr());

		default:
			return nullptr;
	}
}

/*****************************************************************************/

// colour temperature options of a light: "invert" switch (flags bit 64) and
// colour temperature range in mireds as PARAM(3)/PARAM(4) - ZCL lights only
// (Tuya lights use 0..1000 scale); music mode sensitivity as PARAM(2) - Tuya
// LED controllers (GL-SPI-206P) only. Calls enableChannelFlags/Params itself.
void updateLightCTControls(
	Z2S_Core *z2s_core, uint8_t flags_mask, uint8_t params_mask) {

	auto *light = getZ2SLightElement(z2s_core);

	bool has_ct = light && light->hasColorTemperature();
	bool mireds = has_ct && light->usesMireds();
	bool music = light && light->isTuyaLEDController() &&
							 (z2s_core->getZ2SChannelType() != SUPLA_CHANNELTYPE_DIMMER);

	// dimming makes no sense on old CCT-only channels (value = temperature)
	bool dim_option = light && !light->isLegacyCCT();

	if (has_ct)
		flags_mask |= 64;
	if (dim_option)
		flags_mask |= 128;
	if (mireds)
		params_mask |= 4 + 8;
	if (music)
		params_mask |= 2;

	enableChannelFlags(flags_mask);
	enableChannelParams(params_mask);

	if (dim_option)
		ESPUI.updateNumber(
			rgbcct_dim_stops_at_min_switcher, light->isDimStoppingAtMin() ? 1 : 0);

	if (music) {

		ESPUI.updateControlLabel(
			param_2_text, "Music mode sensitivity (1-100; 0 = default 50)");
		ESPUI.updateNumber(param_2_text, z2s_core->getMusicSensitivity());
	}

	if (!has_ct)
		return;

	ESPUI.updateNumber(
		rgbcct_invert_ct_switcher, light->isColorTemperatureInverted() ? 1 : 0);

	if (!mireds)
		return;

	// ESPUI keeps the label pointer - constant strings only
	static const char *const cool_labels[3] = {
		"Coolest colour temperature [mireds] - from profile "
		"(K = 1000000 / mireds; enter 0 to go back to profile/device range)",
		"Coolest colour temperature [mireds] - from device "
		"(K = 1000000 / mireds; enter 0 to go back to profile/device range)",
		"Coolest colour temperature [mireds] - set by user "
		"(K = 1000000 / mireds; enter 0 to go back to profile/device range)" };

	static const char *const warm_labels[3] = {
		"Warmest colour temperature [mireds] - from profile "
		"(e.g. 153 = 6500 K, 370 = 2700 K, 500 = 2000 K)",
		"Warmest colour temperature [mireds] - from device "
		"(e.g. 153 = 6500 K, 370 = 2700 K, 500 = 2000 K)",
		"Warmest colour temperature [mireds] - set by user "
		"(e.g. 153 = 6500 K, 370 = 2700 K, 500 = 2000 K)" };

	uint8_t range_source = 0; // profile

	if (light->isUserCTRange())
		range_source = 2;
	else if (z2s_core->isLightDetectDataValid() &&
					 (z2s_core->getLightCTCoolMireds() == light->getCoolMireds()) &&
					 (z2s_core->getLightCTWarmMireds() == light->getWarmMireds()))
		range_source = 1;

	ESPUI.updateControlLabel(param_3_number, cool_labels[range_source]);
	ESPUI.updateNumber(param_3_number, light->getCoolMireds());

	ESPUI.updateControlLabel(param_4_number, warm_labels[range_source]);
	ESPUI.updateNumber(param_4_number, light->getWarmMireds());
}

/*****************************************************************************/

// PARAM(3) = cool, PARAM(4) = warm; the other end of the range stays as it is
void saveLightCTRange(Z2S_Core *z2s_core, uint8_t channel_slot, bool cool) {

	auto *light = getZ2SLightElement(z2s_core);

	if (!light || !light->usesMireds())
		return;

	int32_t value = ESPUI.getControl(
		cool ? param_3_number : param_4_number)->getValueInt();

	if (value <= 0)
		light->setUserCTRange(0, 0);
	else {

		if (value > 1000)
			value = 1000;

		uint16_t cool_mireds = cool ? value : light->getCoolMireds();
		uint16_t warm_mireds = cool ? light->getWarmMireds() : value;

		if (!light->setUserCTRange(cool_mireds, warm_mireds))
			log_w(
				"invalid colour temperature range %u..%u mireds (50..1000, "
				"cool + 20 <= warm)", cool_mireds, warm_mireds);
	}

	updateChannelInfoLabel(channel_slot, false);
}

/*****************************************************************************/

void updateChannelInfoLabel(
	int16_t channel_slot, bool sort_local_function_selector) {

	Z2S_LOCAL_BUF(char, general_purpose_gui_buffer, 1024, 896);
	char ieee_addr_str[24] = {};

	if (channel_slot == -2)
		channel_slot = ESPUI.getControl(channel_selector)->getValueInt();

	log_i("channel slot %i", channel_slot);

	auto z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);

	if (!z2s_core)
		return;

	z2s_device_params_t z2s_channel = {};

	if (!z2s_core->fillZ2SChannelStruct(z2s_channel))
		return;

	snprintf_P(
	  ieee_addr_str, 24, "%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X",
	  z2s_channel.ieee_addr[7], z2s_channel.ieee_addr[6],
	  z2s_channel.ieee_addr[5], z2s_channel.ieee_addr[4],
	  z2s_channel.ieee_addr[3], z2s_channel.ieee_addr[2],
	  z2s_channel.ieee_addr[1], z2s_channel.ieee_addr[0]);

	log_i("z2s_channel ieee addr %s", ieee_addr_str);

	char logic_operator_desc[112] = "No special functions";
	
	if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {
		
		auto *lah = static_cast<Supla::LocalActionHandlerWithTrigger *>(
			z2s_core->getZ2SElementPtr());
	
		snprintf(
			logic_operator_desc, sizeof(logic_operator_desc), "%s (%u pins)", 
			lah->getOperatorName(), lah->getLogicPinsNumber());
	} 
	else if (z2s_channel.local_channel_type == 
					 LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY) {

		auto *vrelay = static_cast<Supla::Control::LocalVirtualRelay *>(
			z2s_core->getZ2SElementPtr());
		if (vrelay) {
			snprintf(
				logic_operator_desc, sizeof(logic_operator_desc), "%s",
				vrelay->getFunctionName());
		}
	}
#if Z2S_ENABLE_SUPLAN
	else if (z2s_channel.local_channel_type ==
					 LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE) {

		Z2S_suplanRemoteText(
			z2s_channel.Supla_channel, logic_operator_desc,
			sizeof(logic_operator_desc));
	}
#endif

	// not from a Zigbee device
	const bool is_local = (z2s_channel.local_channel_type != 0) &&
		!z2s_core->hasZbDevice();

	snprintf_P(
	  general_purpose_gui_buffer, 896, 
		"<meta charset=\"UTF-8\">"
	  "<b><i>IEEE address</i></b> %s <b>| <i>Short address</i></b> 0x%04X "
		"<b>| <i>endpoint</i></b> 0x%02X <b>| <i>cluster</i></b> 0x%04X<br>"
		"<b><i>Model id</i></b> %s [0x%04X] <b>| <i>channel</i></b> #%u "
		"<b>| <i>secondary channel</i></b> #%u<br><b><i>Type</b></i> %s "
		"<b>| <i>Function</b></i> %s <b>| <i>Sub id</b></i> %d<br>"
		"<b><i>Channel flags</b></i> 0x%08X <b>| <i>ud(1)</b></i> 0x%08X "
		"<b>| <i>ud(2)</b></i> 0x%08X <b>| <i>ud(3)</b></i> 0x%08X "
		"<b>| <i>ud(4)</b></i> 0x%08X <b>| <i>edt</b></i> 0x%02X<br>"
		"<b><i>ZB device</b></i> %s (%s::%s)<br>"
		"<b><i>%s</b></i> %u <b>| <i>dc</b></i> 0x%016llX (%s) [[%u]]",
	  ieee_addr_str, z2s_channel.short_addr, z2s_channel.endpoint,
	  z2s_channel.cluster_id, is_local ?
			local_channel_text : getZ2SDeviceDescName(z2s_channel.model_id),
	  z2s_channel.model_id, z2s_channel.Supla_channel,
	  z2s_channel.Supla_secondary_channel, 
		getSuplaChannelTypeName(z2s_channel.Supla_channel_type), 
		z2s_channel.Supla_channel_func > 0 ? 
		getSuplaChannelFuncName(z2s_channel.Supla_channel_type, 
			z2s_channel.Supla_channel_func) : "none", z2s_channel.sub_id,
	  z2s_channel.user_data_flags, z2s_channel.user_data_1,
	  z2s_channel.user_data_2, z2s_channel.user_data_3, z2s_channel.user_data_4,
	  z2s_channel.extended_data_type, 
		is_local ? local_channel_text : z2s_core->getZbDeviceLocalName(),
		(z2s_channel.local_channel_type == 0) ?
			z2s_core->getZbDeviceManufacturerName() : 
			getZ2SDeviceLocalActionHandlerTypeName(&z2s_channel),
	  (z2s_channel.local_channel_type == 0) ? z2s_core->getZbDeviceModelName() : 
			logic_operator_desc, 
		z2s_core->getLocalGroupId() ? "Local group" : "GUI id",
		static_cast<unsigned>(z2s_core->getLocalGroupId() ? 
			z2s_core->getLocalGroupId() : z2s_channel.gui_control_id), 
		z2s_core->getChannelExtendedDataCounter(),
		z2s_core->getChannelExtendedDataCounterKey(), 
		z2s_core->getZ2SChannelIndex());

	updateLabel_P(
	  zb_channel_info_label, general_purpose_gui_buffer);

	ESPUI.updateText(channel_name_text, z2s_core->getZ2SChannelName());

	enableChannelParams(0);

	ESPUI.updateSelect(local_channel_function_selector, -1);
	enableControlStyle(local_channel_function_selector, false);

	switch (z2s_channel.Supla_channel_type) {

		case SUPLA_CHANNELTYPE_LOCALCHANNEL:
			{

				enableChannelFlags(0);

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {

					enableChannelTimings(1 + 2);  //turn on delay + turn off delay
					ESPUI.updateNumber(keepalive_number, z2s_core->getKeepAliveValue());
					ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());

					enableControlStyle(local_channel_function_selector, true);

					if (sort_local_function_selector) {

						sortLogicOperatorFunctionsSelectorsMain(
					  	z2s_core->getLogicOperator());
					}
					
					ESPUI.updateSelect(
					  local_channel_function_selector, z2s_core->getLogicOperator());
					

					enableChannelParams(2);

					char *working_str_ptr =
					  "Enter logic gate inputs (pins) number (1-32):";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(param_2_text, z2s_core->getLogicPinsNumber());
				}

#if Z2S_ENABLE_SUPLAN
				if (z2s_channel.local_channel_type == 
						LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE) {

					enableChannelTimings(0);
					enableControlStyle(local_channel_function_selector, true);

					if (sort_local_function_selector) {

						buildSupLanRemoteSourceSelectJsonPayload(
							z2s_channel.local_channel_func, 
							local_channel_function_selector);
					}
					ESPUI.updateSelect(
						local_channel_function_selector, z2s_channel.local_channel_func);

					// a button has no value to forward
					const bool can_forward = z2s_channel.local_channel_func !=
						Supla::Z2S_SupLanRemote::SOURCE_LAN_BUTTON;
					enableChannelParams(can_forward ? 7 : 1);

					char *working_str_ptr = 
						"Enter the ID of the channel in Supla Cloud (0 = none)";
					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					ESPUI.updateNumber(
						param_1_text, z2s_core->getSupLanRemoteCloudId());

					if (can_forward) {

						working_str_ptr = "Forward T/H to channel # (-1 = off)";
						ESPUI.updateControlLabel(param_2_text, working_str_ptr);
						ESPUI.updateNumber(
							param_2_text, z2s_core->getSupLanRemoteForwardChannel());

						working_str_ptr = "Source on a Sonoff display (1 or 2)";
						ESPUI.updateControlLabel(param_3_number, working_str_ptr);
						ESPUI.updateNumber(
							param_3_number, 
							z2s_core->getSupLanRemoteForwardSecondSource() ? 2 : 1);
					}
				}
#endif

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_REMOTE_RELAY) {

					enableChannelTimings(0);
					enableChannelParams(3);
					fillRemoteAddressData(channel_slot);

					char *working_str_ptr = "Enter remote relay IP address or mDNS "
					"name. For mDNS use <b><i>mdns://</i></b> prefix, e.g. mdns://my_gateway";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);

					working_str_ptr = "Enter remote relay channel #";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
				}

				if (z2s_channel.local_channel_type == 
						LOCAL_CHANNEL_TYPE_REMOTE_THERMOMETER) {

					enableChannelTimings(2 + 4);
					enableChannelFlags(8);
					enableControlStyle(local_channel_function_selector, true);

					if (sort_local_function_selector) {

						sortRemoteThermometerFunctionsSelectorsMain(
							z2s_channel.local_channel_func);
					}
					
					ESPUI.updateSelect(
						local_channel_function_selector, z2s_channel.local_channel_func);
					

					ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());
					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

					updateResendTemperatureControls(z2s_core, false);
				}

				if (z2s_channel.local_channel_type == 
						LOCAL_CHANNEL_TYPE_CALC_THERMOMETER) {

					enableChannelTimings(4);
					enableChannelFlags(8);
					enableControlStyle(local_channel_function_selector, true);

					if (sort_local_function_selector) {

						sortCalculatedThermometerFunctionsSelectorsMain(
							z2s_channel.local_channel_func);
					}
					
					ESPUI.updateSelect(
						local_channel_function_selector, z2s_channel.local_channel_func);
					

					//ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());
					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

					updateResendTemperatureControls(z2s_core, true);
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_CALC_GPM) {

					enableChannelFlags(0);
					enableControlStyle(local_channel_function_selector, true);

					if (sort_local_function_selector) {

						sortCalculatedGPMFunctionsSelectorsMain(
							z2s_channel.local_channel_func);
					}
					
					ESPUI.updateSelect(
						local_channel_function_selector, z2s_channel.local_channel_func);

					uint8_t cgpm_func = z2s_core->getZ2SLocalChannelFunc();

					if (cgpm_func == CALCULATED_GPM_FUNC_LINEAR_MAP ||
					    cgpm_func == CALCULATED_GPM_FUNC_PI_CONTROL ||
					    cgpm_func == CALCULATED_GPM_FUNC_PID_CONTROL) {

						enableChannelTimings(1 + 2 + 4);
						ESPUI.updateNumber(
							keepalive_number, z2s_core->getKeepAliveValue());
						ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());
						ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

						enableChannelParams(1 + 2 + 4 + 8);

						const char *param1_label = empty_str;
						if (cgpm_func == CALCULATED_GPM_FUNC_LINEAR_MAP) {
							
							param1_label =
							  "Enter Linear Map parameters - format: "
							  "T_min,T_max,Duty_min(0-100),Duty_max(0-100), "
							  "e.g. 20.0,30.0,20,100";
							
							snprintf(
							  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
							  "%.2f,%.2f,%.0f,%.0f",
							  z2s_core->getCalculatedGpmParam1(),
							  z2s_core->getCalculatedGpmParam2(),
							  z2s_core->getCalculatedGpmParam3(),
							  z2s_core->getCalculatedGpmParam4());
						} 
						else if (cgpm_func == CALCULATED_GPM_FUNC_PI_CONTROL) {
							
							param1_label =
							  "Enter PI parameters - format: Setpoint,Kp,Ki "
							  "(Setpoint unused if PARAM(3) is HVAC; Kp > 0 heat, Kp < 0 cool), "
							  "e.g. 21.5,10.0,0.05";
							
							snprintf(
							  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
							  "%.2f,%.3f,%.4f",
							  z2s_core->getCalculatedGpmParam1(),
							  z2s_core->getCalculatedGpmParam2(),
							  z2s_core->getCalculatedGpmParam3());
						} 
						else {
							
							param1_label =
							  "Enter PID parameters - format: Setpoint,Kp,Ki,Kd "
							  "(Setpoint unused if PARAM(3) is HVAC; Kp > 0 heat, Kp < 0 cool), "
							  "e.g. 21.5,10.0,0.05,1.0";

							snprintf(
							  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
							  "%.2f,%.3f,%.4f,%.3f",
							  z2s_core->getCalculatedGpmParam1(),
							  z2s_core->getCalculatedGpmParam2(),
							  z2s_core->getCalculatedGpmParam3(),
							  z2s_core->getCalculatedGpmParam4());
						}

						ESPUI.updateControlLabel(param_1_text, param1_label);
						ESPUI.updateText(param_1_text, general_purpose_gui_buffer);

						const char *param2_label =
						  "Enter sensor offline failsafe PWM duty: "
						  "-1 = hold last value, 0-100 = forced duty (%)";
						ESPUI.updateControlLabel(param_2_text, param2_label);
						ESPUI.updateNumber(
						  param_2_text, z2s_core->getCalculatedGpmFailsafeDuty());

						ESPUI.updateControlLabel(
						  param_3_number, src_thermometer_or_hvac_channel_desc);
						ESPUI.updateNumber(param_3_number, z2s_core->getSourceChannel());

						ESPUI.updateControlLabel(
						  param_4_number, dst_local_pwm_channel_desc);
						uint8_t dst_ch = z2s_core->getDestinationChannel();
						ESPUI.updateNumber(
						  param_4_number, (dst_ch == 0xFF) ? -1 : dst_ch);
					} 
					else {

						enableChannelTimings(4);
						ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

						enableChannelParams(4);
						ESPUI.updateControlLabel(
						  param_3_number, src_thermometer_channel_desc);
						ESPUI.updateNumber(param_3_number, z2s_core->getSourceChannel());
					}
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_VIRTUAL_BINARY) {

					enableChannelTimings(4);

					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY) {

					enableChannelTimings(0);
					enableControlStyle(local_channel_function_selector, true);

					uint8_t vrelay_func = z2s_core->getZ2SLocalChannelFunc();
					if (vrelay_func == 0) {

						vrelay_func = LOCAL_VIRTUAL_RELAY_FUNC_SWITCH_RESTORE;
						z2s_core->setZ2SLocalChannelFunc(vrelay_func, false);
					}

					if (sort_local_function_selector) {
						sortLocalVirtualRelayFunctionsSelectorsMain(vrelay_func);
					}

					ESPUI.updateSelect(local_channel_function_selector, vrelay_func);

					if (vrelay_func == LOCAL_VIRTUAL_RELAY_FUNC_ASTABLE) {
						enableChannelParams(1);
						const char *param1_label =
						  "Enter Astable parameters - format: "
						  "T_on(ms),T_off(ms),Cycle_limit(0=infinite), "
						  "e.g. 1000,1000,0";

						snprintf(
						  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
						  "%lu,%lu,%lu",
						  z2s_core->getLocalVirtualRelayTOnMs(),
						  z2s_core->getLocalVirtualRelayTOffMs(),
						  z2s_core->getLocalVirtualRelayCycleLimit());

						ESPUI.updateControlLabel(param_1_text, param1_label);
						ESPUI.updateText(param_1_text, general_purpose_gui_buffer);
					}
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_HTTP_BINARY) {

					enableChannelTimings(4); 
					enableChannelParams(1);  

					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

					char *working_str_ptr =
					  "Enter HTTP GET URL (e.g. http://192.168.1.50:8000/KEY for Satel"
						" ETHM-1 Plus):";
					ESPUI.updateControlLabel(param_1_text, working_str_ptr);

					channel_extended_data_http_binary_t hb_data = {};
					
					if (z2s_core->loadChannelExtendedData(
					    	CHANNEL_EXTENDED_DATA_TYPE_HTTP_BINARY, (uint8_t *)&hb_data)) {
						
						working_str = hb_data.url;
					} 
					else {
						
						working_str = empty_str;
					}
					ESPUI.updateText(param_1_text, working_str);
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_RELAY) {

					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr =
					  "Enter local relay GPIO pin number.";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					ESPUI.updateNumber(param_1_text, z2s_core->getLocalRelayGpioPin());

					working_str_ptr = "Enter local relay ON value.";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(param_2_text, z2s_core->getLocalRelayHighIsOn());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_HVAC) {

					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr = "Enter local hvac GPIO pin number:";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					ESPUI.updateNumber(param_1_text, z2s_core->getLocalHvacGpioPin());

					working_str_ptr = "Enter local hvac ON value:";

					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(param_2_text, z2s_core->getLocalHvacHighIsOn());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_BINARY) {

					enableChannelTimings(0);
					enableChannelParams(1 + 2 + 4);

					char *working_str_ptr = "Enter local binary GPIO pin number:";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					ESPUI.updateNumber(param_1_text, z2s_core->getLocalBinaryGpioPin());

					working_str_ptr = "Enter local binary logic type value: 0 = normal"
					" logic, 1 = inverted logic";
					
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(
						param_2_text, z2s_core->getLocalBinaryInvertLogic());

					working_str_ptr = "Enter local binary pull up value: 0 = no pull"
					" up, 1 = pull up";
					ESPUI.updateControlLabel(param_3_number, working_str_ptr);
					ESPUI.updateNumber(param_3_number, z2s_core->getLocalBinaryPullUp());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_DS18B20) {

					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr =
					  "Enter local DS18B20 address, e.g. 28FF55CA6B18018D or leave it "
						"blank for single sensor";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);

					if (z2s_core->getLocalDS18B20Address()) {

						char ds_address_str[17] = {};

						bytesToHex(
						  z2s_core->getLocalDS18B20Address(), ds_address_str,
						  sizeof(ds_address_str));
						ESPUI.updateText(param_1_text, ds_address_str);
					} else
						ESPUI.updateText(param_1_text, empty_str);

					working_str_ptr = "Enter local DS18B20 pin value";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(param_2_text, z2s_core->getLocalDS18B20GpioPin());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_HCSR04) {

					enableChannelTimings(0);
					enableChannelParams(1);

					char *working_str_ptr =
					  "Enter local HC-SR04 parameters - use this format: TrigPin,"
						"EchoPin,MinIn,MaxIn,MinOut,MaxOut, e.g. 5,6,0,500,0,500";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					sprintf(
					  general_purpose_gui_buffer, "%i,%i,%u,%u,%u,%u",
					  z2s_core->getLocalHCSR04TrigPin(), z2s_core->getLocalHCSR04EchoPin(),
					  z2s_core->getLocalHCSR04MinIn(), z2s_core->getLocalHCSR04MaxIn(),
					  z2s_core->getLocalHCSR04MinOut(), z2s_core->getLocalHCSR04MaxOut());

					ESPUI.updateText(param_1_text, general_purpose_gui_buffer);
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_SHT3X) {
					
					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr =
					  "Enter local SHT3x parameters: use this format:<br>SDApin,SCLpin"
						", e.g. 21,22";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					sprintf(general_purpose_gui_buffer, "%i,%i",
					  z2s_core->getLocalSHT3xSdaPin(), z2s_core->getLocalSHT3xSclPin());

					ESPUI.updateText(param_1_text, general_purpose_gui_buffer);

					working_str_ptr = "Enter local SHT3x address (decimal or 0x hex, "
						"e.g. 68 or 0x44)";
					
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(param_2_text, z2s_core->getLocalSHT3xAddress());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_SHT4X) {
					
					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr =
					  "Enter local SHT4x parameters: use this format:<br>SDApin,SCLpin"
						", e.g. 21,22";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					sprintf(general_purpose_gui_buffer, "%i,%i",
					  z2s_core->getLocalSHT4xSdaPin(), z2s_core->getLocalSHT4xSclPin());

					ESPUI.updateText(param_1_text, general_purpose_gui_buffer);

					working_str_ptr =
					  "Enter local SHT4x address (decimal or 0x hex, e.g. 68 or 0x44)";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					snprintf(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "0x%02X", (uint8_t)z2s_core->getLocalSHT4xAddress());
					ESPUI.updateText(param_2_text, general_purpose_gui_buffer);
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_BH1750) {
					
					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr =
					  "Enter local BH1750 parameters: use this format:<br>SDApin,SCLpin"
						", e.g. 21,22";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					sprintf(general_purpose_gui_buffer, "%i,%i",
					  z2s_core->getLocalBH1750SdaPin(), z2s_core->getLocalBH1750SclPin());

					ESPUI.updateText(param_1_text, general_purpose_gui_buffer);

					working_str_ptr = "Enter local BH1750 address (decimal or 0x hex, "
						"e.g. 35 or 0x23)";
					
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(param_2_text, z2s_core->getLocalBH1750Address());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_MAX44009) {
					
					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr =
					  "Enter local MAX44009 parameters: use this format:<br>SDApin,SCLpin"
						", e.g. 21,22";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					sprintf(general_purpose_gui_buffer, "%i,%i",
					  z2s_core->getLocalMAX44009SdaPin(),
					  z2s_core->getLocalMAX44009SclPin());

					ESPUI.updateText(param_1_text, general_purpose_gui_buffer);

					working_str_ptr =
					  "Enter local MAX44009 address (decimal or 0x hex, e.g. 74 or 0x4A)";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					snprintf(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "0x%02X", (uint8_t)z2s_core->getLocalMAX44009Address());
					ESPUI.updateText(param_2_text, general_purpose_gui_buffer);
				}

				if (z2s_channel.local_channel_type == 
				      LOCAL_CHANNEL_TYPE_I2C_GROUP_GPM) {

					// values come from the group's first channel: no settings here
					enableChannelTimings(0);
				}

				if (z2s_core->isLocalI2CGroupType() &&
				    (z2s_channel.sub_id == LOCAL_I2C_GROUP_SID_MAIN)) {

					enableChannelTimings(4);
					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

					// AHT10/AHT20 alone: fixed address, no pressure -> pins only
					bool is_ahtx0 = 
					  (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_I2C_AHTX0);

					enableChannelParams(is_ahtx0 ? 1 : (1 + 2 + 4));

					char *working_str_ptr =
					  "Enter sensor I2C pins: use this format:<br>SDApin,SCLpin"
						", e.g. 21,22";

					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					sprintf(general_purpose_gui_buffer, "%i,%i",
					  z2s_core->getLocalI2CGroupSdaPin(), 
						z2s_core->getLocalI2CGroupSclPin());

					ESPUI.updateText(param_1_text, general_purpose_gui_buffer);

					working_str_ptr = (char *)(
						(z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_I2C_SCD4X) ?
						"Sensor I2C address (SCD4x: always 0x62)" :
						(z2s_channel.local_channel_type == 
						  LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280) ?
						"Enter BMP280 I2C address (0x76 or 0x77; AHT20 is always "
						"0x38)" :
						"Enter sensor I2C address (0x76 or 0x77)");
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					snprintf(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "0x%02X", (uint8_t)z2s_core->getLocalI2CGroupAddress());
					ESPUI.updateText(param_2_text, general_purpose_gui_buffer);

					working_str_ptr = (char *)(
						(z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_I2C_SCD4X) ?
						"Enter altitude in meters (CO2 compensation, 0 = sea level)" :
						"Enter altitude in meters (sea-level pressure, 0 = measured "
						"pressure)");
					ESPUI.updateControlLabel(param_3_number, working_str_ptr);
					ESPUI.updateNumber(
					  param_3_number, z2s_core->getLocalI2CGroupAltitude());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_ADC) {
					
					enableChannelTimings(0);
					enableChannelParams(1 + 2);

					char *working_str_ptr = "Enter local ADC pin number:";
					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
					ESPUI.updateNumber(param_1_text, z2s_core->getLocalAdcPin());

					working_str_ptr = "Enter local ADC attenuation:";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(param_2_text, z2s_core->getLocalAdcAttenuation());
				}

				if (z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_PWM) {

					enableChannelTimings(0);
					enableChannelParams(1 + 2 + 4);

					char *working_str_ptr =
					  "Enter local PWM parameters - use this format: "
					  "Pin,FreqHz,MinDuty(0-100),MaxDuty(1-100), e.g. 18,5000,20,100";
					ESPUI.updateControlLabel(param_1_text, working_str_ptr);

					sprintf(
					  general_purpose_gui_buffer, "%d,%lu,%u,%u",
					  z2s_core->getLocalPwmGpioPin(),
					  z2s_core->getLocalPwmFreqHz(),
					  z2s_core->getLocalPwmMinDuty(),
					  z2s_core->getLocalPwmMaxDuty());

					ESPUI.updateText(param_1_text, general_purpose_gui_buffer);

					working_str_ptr =
					  "Enter local PWM logic type: 0 = normal (active HIGH), "
					  "1 = inverted (active LOW)";
					ESPUI.updateControlLabel(param_2_text, working_str_ptr);
					ESPUI.updateNumber(
					  param_2_text, z2s_core->getLocalPwmInvertLogic());

					working_str_ptr =
					  "Enter local PWM resolution in bits (8-12, default 10):";
					ESPUI.updateControlLabel(param_3_number, working_str_ptr);
					ESPUI.updateNumber(
					  param_3_number, z2s_core->getLocalPwmResolutionBits());
				}

				if (z2s_channel.local_channel_type == 
						LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER) {

					enableChannelTimings(4);
					enableChannelFlags(8);

					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

					updateResendTemperatureControls(z2s_core, true);
				}
			}
			break;


		case SUPLA_CHANNELTYPE_BINARYSENSOR:
			{

				enableChannelTimings(6);  //timeout+debounce
				ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());

				ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

				enableChannelFlags(5 + 16);

				ESPUI.updateNumber(
				  disable_channel_notifications_switcher, 
					(z2s_channel.user_data_flags & 
					 USER_DATA_FLAG_DISABLE_NOTIFICATIONS) ? 1 : 0);

				ESPUI.updateNumber(
				  set_sorwns_on_start_switcher, 
					(z2s_channel.user_data_flags & 
					 USER_DATA_FLAG_SET_SORWNS_ON_START) ? 1 : 0);

				enableChannelParams(1);

				ESPUI.updateNumber(
				  param_1_text, z2s_channel.rain_intensity_treshold);

				char *working_str_ptr ="Virtual Binary custom param enter rain "
					"intensity threshold currently unused for other sensors ";

				ESPUI.updateControlLabel(param_1_text, working_str_ptr);
			}
			break;


		case SUPLA_CHANNELTYPE_ACTIONTRIGGER:
			{

				//action_trigger_hold_ms + timeout + debounce
				enableChannelTimings(1 + 2 + 4);

				ESPUI.updateNumber(keepalive_number, z2s_channel.action_trigger_hold_ms);

				ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());

				ESPUI.updateNumber(refresh_number, z2s_channel.debounce_ms);

				enableChannelFlags(16);
			}
			break;


		case SUPLA_CHANNELTYPE_THERMOMETER:
		case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR:
		case SUPLA_CHANNELTYPE_PRESSURESENSOR:
			{

				enableChannelFlags(4 + 8 + 16);
				enableChannelTimings(6);  //timeout only

				ESPUI.updateNumber(
				  set_sorwns_on_start_switcher, (z2s_channel.user_data_flags & USER_DATA_FLAG_SET_SORWNS_ON_START) ? 1 : 0);

				ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());
				ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

				updateResendTemperatureControls(z2s_core, false);
			}
			break;


		case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
			{

				enableChannelTimings(2);  //timeout
				enableChannelFlags(4 + 16);
				enableChannelParams(3);

				char *working_str_ptr = "Enter GPM temporary deactivation threshold"
					" value:";

				ESPUI.updateControlLabel(param_1_text, working_str_ptr);

				working_str_ptr = "Enter GPM temporary deactivation duration [s]";
				ESPUI.updateControlLabel(param_2_text, working_str_ptr);
			}
			break;


		case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER:
			{

				enableChannelTimings(2);  //timeout
				ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());

				enableChannelFlags(4 + 16);
				ESPUI.updateNumber(
				  set_sorwns_on_start_switcher,
					(z2s_channel.user_data_flags &
					 USER_DATA_FLAG_SET_SORWNS_ON_START) ? 1 : 0);

				enableChannelParams(0);
			}
			break;


		case SUPLA_CHANNELTYPE_HVAC:
			{

				enableChannelTimings(1 + 2);  //keepalive + timeout

				ESPUI.updateNumber(keepalive_number, z2s_core->getKeepAliveValue());

				ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());

				enableChannelFlags(2 + 16);
				ESPUI.updateNumber(
				  trv_auto_to_schedule_switcher, (z2s_channel.user_data_flags & 
					USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE) ? 1 : 0);

				uint8_t fixed_correction_flag = (z2s_channel.user_data_flags & 
				USER_DATA_FLAG_TRV_FIXED_CORRECTION) ? 1 : 0;

				ESPUI.updateNumber(
				  trv_fixed_calibration_switcher, fixed_correction_flag);

				ESPUI.updateNumber(
				  trv_auto_to_schedule_manual_switcher, (z2s_channel.user_data_flags & 
					USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE_MANUAL) ? 1 : 0);

				ESPUI.updateNumber(
				  trv_auto_to_schedule_manual_switcher, (z2s_channel.user_data_flags & 
					USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE_MANUAL) ? 1 : 0);

				ESPUI.updateNumber(
				  trv_cooperative_childlock_switcher, (z2s_channel.user_data_flags & 
					USER_DATA_FLAG_TRV_COOPERATIVE_CHILDLOCK) ? 1 : 0);

				if (fixed_correction_flag) {

					enableChannelParams(1);

					ESPUI.updateNumber(
					  param_1_text, z2s_channel.hvac_fixed_temperature_correction);

					char *working_str_ptr = "Thermostat custom parameter enter "
						"calibration fixed value (temperature x100), e.g. to set "
						"correction to -1 enter -100";
					ESPUI.updateControlLabel(param_1_text, working_str_ptr);
				} else
					enableChannelParams(0);
			}
			break;


		case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
		case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
			{

				// Tuya LED controller (GL-SPI-206P): + refresh = send gap in ms
				bool tuya_led = (z2s_channel.local_channel_type == 0) &&
					(z2s_core->getChannelModelId() ==
					 Z2S_DEVICE_DESC_TUYA_RGBWCT_LED_EF00);

				enableChannelTimings(tuya_led ? 7 : 3);  //timeout + keepalive (+ refresh)

				ESPUI.updateNumber(keepalive_number, z2s_core->getKeepAliveValue());

				ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());

				if (tuya_led)
					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshMs());

				// flags 16 + params 1, colour temperature controls when supported
				updateLightCTControls(z2s_core, 16, 1);

				ESPUI.updateNumber(param_1_text, z2s_channel.rgb_color_mode);

				char *working_str_ptr = "RGB custom param enter numeric value"
					" to select RGB MODE";

				ESPUI.updateControlLabel(param_1_text, working_str_ptr);
			}
			break;


		case SUPLA_CHANNELTYPE_RELAY:
		case SUPLA_CHANNELTYPE_VALVE_OPENCLOSE:
		case SUPLA_CHANNELTYPE_DIMMER:
			{

				if (z2s_channel.local_channel_type == 0) {

					enableChannelTimings(1 + 2 + 4);  //timeout + keepalive + refresh

					ESPUI.updateNumber(keepalive_number, z2s_core->getKeepAliveValue());
					ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());
					ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

					enableChannelFlags(16);

					if (z2s_channel.Supla_channel_type == SUPLA_CHANNELTYPE_DIMMER)
						updateLightCTControls(z2s_core, 16, 0);

					auto *el = z2s_core->getZ2SElementPtr();
					if (z2s_channel.Supla_channel_type == SUPLA_CHANNELTYPE_RELAY &&
					    el && el->getChannel() &&
					    el->getChannel()->isRollerShutterRelayType()) {

						enableChannelParams(4); // PARAM(3)
						ESPUI.updateControlLabel(
						  param_3_number,
						  "Enter post-command ping delay (s) [0 = disabled]");
						ESPUI.updateNumber(
						  param_3_number,
						  z2s_core->getRollerShutterPostCmdPingDelayS());
					}
				}
			}
			break;


		case SUPLA_CHANNELTYPE_ELECTRICITY_METER: {

    	enableChannelTimings(7);  //timeout + keepalive + refresh
    	ESPUI.updateNumber(keepalive_number, z2s_core->getKeepAliveValue());
    	ESPUI.updateNumber(timeout_number, z2s_core->getTimeoutValue());
    	ESPUI.updateNumber(refresh_number, z2s_core->getRefreshValue());

    	enableChannelFlags(16 + 32);
    	ESPUI.updateNumber(
      	em_sw_reverse_energy_switcher,
      	(z2s_channel.user_data_flags &
       	USER_DATA_FLAG_EM_SW_REVERSE_ENERGY) ? 1 : 0);
  	} break;


		default:
			{

				enableChannelTimings(0);
				enableChannelFlags(16);
			}
			break;
	}
	if (z2s_channel.local_channel_type != 0)
		ESPUI.updateNumber(
		  skip_subdevice_registation_switcher, (z2s_channel.user_data_flags & USER_DATA_FLAG_SKIP_SUBDEVICE_REGISTRATION) ? 1 : 0);
}

/*****************************************************************************/

void channelSelectorCallback(BasicControl *sender, int type, void *param) {

	int sender_value = type;

	if (sender)
		sender_value = sender->getValueInt();

	log_i("selector value = %ld", sender_value);

	if ((sender_value < 0) || (sender_value >= Z2S_ELEMENTS_MAX_NUMBER) || 
			(sender_value == GATEWAY_EVENTS_CHANNEL_INDEX)) {

		enableChannelControls(false);
		return;
	}

	enableChannelControls(true);

	addGUICommand(gui_cmd_update_channel_info, sender_value);
}

/*****************************************************************************/

void getZigbeeDeviceQueryCallback(
	BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(
		  gui_cmd_get_zbdevice_query_callback, (int32_t)(uint32_t)param);
}

/*****************************************************************************/

void getZigbeeDeviceQueryMain(int32_t query_flag) {

	char general_purpose_gui_buffer[96] = {};

	int32_t selected_slot = ESPUI.getControl(device_selector)->getValueInt();
	if (selected_slot < 0)
		return;

	uint8_t device_selector_value = (uint8_t)selected_slot;
	log_i("device_selector value %u", device_selector_value);

	zbg_device_params_t device = {};
	device.endpoint   = 1;
	device.cluster_id = 0;

	{
		Z2S_DevicesLock lock;
		Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(
			device_selector_value);
		if (!z2s_device)
			return;

		memcpy(
		  &device.ieee_addr,
		  z2s_device->getDeviceIeeeAddress(),
		  sizeof(esp_zb_ieee_addr_t));
		device.short_addr = z2s_device->getDeviceShortAddress();
	}

	switch ((uint32_t)query_flag) {

		case GUI_CB_SWBUILD_FLAG: { // software build ID + app version (+ Tuya MCU)

			// Tuya modules usually reject 0x4000 - show 0x0001 too and,
			// for TS0601, the MCU version (EF00 0x10 -> 0x11)
			char sw_build[16] = "-";
			bool sw_ok = false, app_ok = false, mcu_ok = false;
			uint8_t app_version = 0, mcu_version = 0;
			bool is_tuya_ef00 = false;

			{
				Z2S_DevicesLock lock;
				Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(
					device_selector_value);
				if (z2s_device)
					is_tuya_ef00 = z2s_device->isModelName("TS0601");
			}

			zbGateway.clearQueryBasicClusterData();
			if (zbGateway.zbQueryDeviceBasicCluster(
			      &device, true, ESP_ZB_ZCL_ATTR_BASIC_SW_BUILD_ID) &&
			    (strlen(
			       zbGateway.getQueryBasicClusterData()->software_build_ID) > 0)) {
				strncpy(
				  sw_build, zbGateway.getQueryBasicClusterData()->software_build_ID,
				  sizeof(sw_build) - 1);
				sw_ok = true;
			}

			zbGateway.clearQueryBasicClusterData();
			if (zbGateway.zbQueryDeviceBasicCluster(
			      &device, true, ESP_ZB_ZCL_ATTR_BASIC_APPLICATION_VERSION_ID)) {
				app_version =
				  zbGateway.getQueryBasicClusterData()->zcl_application_version_id;
				app_ok = true;
			}

			if (is_tuya_ef00) {

				uint32_t last_ms = tuya_mcu_version_ms;
				uint8_t seq[2] = {0x00, 0x02};

				zbGateway.sendCustomClusterCmd(
				  &device, TUYA_PRIVATE_CLUSTER_EF00, TUYA_MCU_VERSION_REQUEST,
				  ESP_ZB_ZCL_ATTR_TYPE_SET, 2, seq, false);

				for (uint8_t i = 0; i < 30; i++) { // up to 3 s

					vTaskDelay(pdMS_TO_TICKS(100));
					if ((tuya_mcu_version_ms != last_ms) &&
					    (tuya_mcu_version_short_addr == device.short_addr)) {
						mcu_version = tuya_mcu_version_value;
						mcu_ok = true;
						break;
					}
				}
			}

			if (!sw_ok && !app_ok && !mcu_ok) {
				updateLabel_C(rssilabel, device_query_failed_str);
				break;
			}

			int len = snprintf(
			  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
			  "SW: %s", sw_build);

			if (app_ok && (len > 0) && (len < (int)sizeof(general_purpose_gui_buffer)))
				len += snprintf(
				  general_purpose_gui_buffer + len,
				  sizeof(general_purpose_gui_buffer) - len,
				  " | APP: 0x%02X (%u.%u.%u)", app_version, (app_version >> 6) & 0x03,
				  (app_version >> 4) & 0x03, app_version & 0x0F);

			if (mcu_ok && (len > 0) && (len < (int)sizeof(general_purpose_gui_buffer)))
				snprintf(
				  general_purpose_gui_buffer + len,
				  sizeof(general_purpose_gui_buffer) - len,
				  " | MCU: %u.%u.%u", (mcu_version >> 6) & 0x03,
				  (mcu_version >> 4) & 0x03, mcu_version & 0x0F);

			updateLabel_P(rssilabel, general_purpose_gui_buffer);
		} break;

		case GUI_CB_RSSI_FLAG: { // RSSI

			if (zbGateway.sendCustomClusterCmd(
			      &device, 0x0003, 0x0000, ESP_ZB_ZCL_ATTR_TYPE_NULL, 0, nullptr,
			      true)) {

				int8_t last_rssi = 0;
				{
					Z2S_DevicesLock lock;
					Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(
						device_selector_value);
					if (z2s_device)
						last_rssi = z2s_device->getRssi();
				}
				snprintf_P(
				  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
				  "%d", last_rssi);
				updateLabel_P(rssilabel, general_purpose_gui_buffer);
			} else
				updateLabel_C(rssilabel, device_query_failed_str);
		} break;
	}
}

/*****************************************************************************/

void getClustersAttributesQueryCallback(
  BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(
		  gui_cmd_get_clusters_attributes_query_callback, (int32_t)param);
}

/*****************************************************************************/

void getClustersAttributesQueryMain(int32_t custom_flag) {

	char general_purpose_gui_buffer[512] = {};

	if (ESPUI.getControl(
	           clusters_attributes_table[clusters_attributes_device_selector])
	      ->getValueInt()
	    >= 0) {

		zbg_device_params_t device;

		uint16_t c_a_device_selector = clusters_attributes_table[
			clusters_attributes_device_selector];

		log_i("device_selector value %u",
		      ESPUI.getControl(c_a_device_selector)->getValueInt());

		device.endpoint = ESPUI.getControl(
			clusters_attributes_table[device_endpoint_number])->getValueInt();

		device.cluster_id = 0;

		/*memcpy(
		  &device.ieee_addr, z2s_zb_devices_table[ESPUI.getControl(c_a_device_selector)->getValueInt()].ieee_addr,
		  sizeof(esp_zb_ieee_addr_t));*/

		Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(
      ESPUI.getControl(c_a_device_selector)->getValueInt());

    if (z2s_device) {
      memcpy(
        &device.ieee_addr, z2s_device->getDeviceIeeeAddress(),
        sizeof(esp_zb_ieee_addr_t));
    }
		else
			return;

		/*device.short_addr = z2s_zb_devices_table[ESPUI.getControl(
		                                                c_a_device_selector)
		                                           ->getValueInt()]
		                      .short_addr;*/

		device.short_addr = z2s_device->getDeviceShortAddress();

		uint16_t cluster_id = ESPUI.getControl(clusters_attributes_table[
			device_cluster_selector])->getValueInt();

		uint16_t attribute_id = strtoul(ESPUI.getControl(
			clusters_attributes_table[device_attribute_id_text])->getValueCstr(),
		  nullptr, 0);

		uint8_t attribute_type_idx = ESPUI.getControl(
			clusters_attributes_table[
				device_attribute_type_selector])->getValueInt();

		uint8_t attribute_type = attribute_type_idx < 0xFF ? 
			zigbee_datatypes[attribute_type_idx].zigbee_datatype_id : 0xFF;

		bool sync_cmd = ESPUI.getControl(
		  clusters_attributes_table[device_async_switcher])->getValueInt() == 0;

		uint8_t manuf_specific = (ESPUI.getControl(
			clusters_attributes_table[manufacturer_code_switcher])->getValueInt() ==
		  0) ? 0 : 1;

		uint16_t manuf_code = (ESPUI.getControl(
		  clusters_attributes_table[manufacturer_code_selector])->getValueInt() > 
			0) ? ESPUI.getControl(clusters_attributes_table[
				manufacturer_code_selector])->getValueInt()  : 0;

		uint8_t src_endpoint = GATEWAY_ENDPOINT_NUMBER;

		if ((device.endpoint == SHELLY_RPC_CLUSTER_ENDPOINT_ID) && 
				(cluster_id == SHELLY_CUSTOM_CLUSTER_ID_RPC) && manuf_specific && 
				(manuf_code == SHELLY_MANUFACTURER_CODE))
			src_endpoint++;

		switch (custom_flag) {


			case GUI_CB_READ_ATTR_FLAG:
				{  //read attribute

					bool result = zbGateway.sendAttributeRead(
					  &device, cluster_id, attribute_id, sync_cmd,
					  ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, manuf_specific, manuf_code,
					  src_endpoint);

					if (result) {
						if (*zbGateway.getReadAttrStatusLastResult() == ESP_ZB_ZCL_STATUS_SUCCESS) {

							uint64_t readAttrValue;
							esp_zb_uint48_t readAttrValue48;
							esp_zb_uint24_t readAttrValue24;
							uint8_t attribute_size =
							  zbGateway.getReadAttrLastResult()->data.size;

							uint8_t *data_value =
							  (uint8_t *)zbGateway.getReadAttrLastResult()->data.value;

							char read_attribute_str[(attribute_size * 2) + 1];
							const char hex_chars[] = "0123456789ABCDEF";

							for (uint8_t i = 0; i < attribute_size; ++i) {

								read_attribute_str[i * 2] = hex_chars[((*(data_value + i)) >> 4) & 0x0F];
								read_attribute_str[i * 2 + 1] = hex_chars[(*(data_value + i)) & 0x0F];
							}
							read_attribute_str[attribute_size * 2] = '\0';

							/*switch (attribute_size) {


							case 1: 
								
								readAttrValue = 
									*(uint8_t *)zbGateway.getReadAttrLastResult()->data.value; 
							break;
							

							case 2: 
								readAttrValue = 
									*(uint16_t *)zbGateway.getReadAttrLastResult()->data.value; 
							break;
							

							case 3: {
								
									readAttrValue24 = 
										*(esp_zb_uint24_t *)zbGateway.getReadAttrLastResult()->data.value; 

									readAttrValue = 
										(((uint64_t)readAttrValue24.high) << 16) + readAttrValue24.low;
							} break;
							
							case 4: 
								readAttrValue = 
									*(uint32_t *)zbGateway.getReadAttrLastResult()->data.value; 
							break;
							
							case 6: {

								readAttrValue48 = 
									*(esp_zb_uint48_t *)zbGateway.getReadAttrLastResult()->data.value; 
								readAttrValue = 
									(((uint64_t)readAttrValue48.high) << 32) + readAttrValue48.low;
							} break;
							
							case 8: 
								readAttrValue = 
									*(uint64_t *)zbGateway.getReadAttrLastResult()->data.value; 
							break;
						}*/

							sprintf_P(
							  general_purpose_gui_buffer,
							  "Reading attribute successful!<br>Data value is:<br> %s"
							  "<br>Data type is %s(0x%X)<br>Data size is 0x%02X",
							  read_attribute_str, getZigbeeDataTypeName(zbGateway.getReadAttrLastResult()->data.type),
							  zbGateway.getReadAttrLastResult()->data.type,
							  zbGateway.getReadAttrLastResult()->data.size);

							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  general_purpose_gui_buffer);
						} else {

							sprintf_P(
							  general_purpose_gui_buffer,
							  "Reading attribute failed!<br>"
							  "Status = %s(0x%02X)<br>"
							  "Attribute id = 0x%04X",
							  esp_zb_zcl_status_to_name(*zbGateway.getReadAttrStatusLastResult()),
							  *zbGateway.getReadAttrStatusLastResult(),
							  zbGateway.getReadAttrLastResult()->id);

							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  general_purpose_gui_buffer);
						}
					} else {
						if (sync_cmd)
							updateLabel_C(
							  clusters_attributes_table[device_read_attribute_label],
							  device_query_failed_str);
						else
							updateLabel_C(
							  clusters_attributes_table[device_read_attribute_label],
							  device_async_query_str);
					}
				}
				break;

			case GUI_CB_READ_CONFIG_FLAG:
				{  //read attribute config report

					bool result = zbGateway.readClusterReportCfgCmd(
					  &device, cluster_id, attribute_id, sync_cmd,
					  ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, manuf_specific, manuf_code);

					if (result) {

						if (zbGateway.getReportConfigRespVariableLastResult()->status == ESP_ZB_ZCL_STATUS_SUCCESS) {

							sprintf_P(
							  general_purpose_gui_buffer, "Reading attribute config report"
							                              " successful! <br>Attribute id is 0x%X<br>Data type is %s(0x%X)"
							                              "<br>Min interval is %u(0x%x)<br>Max interval is %u(0x%X)<br>"
							                              "Delta is %u(0x%X)",
							  zbGateway.getReportConfigRespVariableLastResult()->attribute_id,
							  getZigbeeDataTypeName(
							    zbGateway.getReportConfigRespVariableLastResult()->client.attr_type),
							  zbGateway.getReportConfigRespVariableLastResult()->client.attr_type,
							  zbGateway.getReportConfigRespVariableLastResult()->client.min_interval,
							  zbGateway.getReportConfigRespVariableLastResult()->client.min_interval,
							  zbGateway.getReportConfigRespVariableLastResult()->client.max_interval,
							  zbGateway.getReportConfigRespVariableLastResult()->client.max_interval,
							  zbGateway.getReportConfigRespVariableLastResult()->client.delta[0],
							  zbGateway.getReportConfigRespVariableLastResult()->client.delta[0]);

							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  general_purpose_gui_buffer);
						} else {

							sprintf_P(
							  general_purpose_gui_buffer, "Reading attribute config report "
							                              "failed!<br>Status = %s(0x%02X)<br>Attribute id = 0x%04X<br>",
							  esp_zb_zcl_status_to_name(
							    zbGateway.getReportConfigRespVariableLastResult()->status),
							  zbGateway.getReportConfigRespVariableLastResult()->status,
							  zbGateway.getReportConfigRespVariableLastResult()->attribute_id);

							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  general_purpose_gui_buffer);
						}
					} else {
						if (sync_cmd)
							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  device_query_failed_str);
						else
							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  device_async_query_str);
					}
				}
				break;

			case GUI_CB_CONFIG_REPORT_FLAG:
				{  //configure reporting

					uint16_t min_interval = ESPUI.getControl(
					                               clusters_attributes_table[device_config_min_number])
					                          ->getValueInt();

					uint16_t max_interval = ESPUI.getControl(
					                               clusters_attributes_table[device_config_max_number])
					                          ->getValueInt();

					uint16_t delta = ESPUI.getControl(
					                        clusters_attributes_table[device_config_delta_number])
					                   ->getValueInt();

					float delta_f = delta;
					uint8_t delta_8 = delta;
					void *delta_ptr = &delta;

					switch (attribute_type) {


						case ESP_ZB_ZCL_ATTR_TYPE_SINGLE:

							delta_ptr = &delta_f;
							break;


						case ESP_ZB_ZCL_ATTR_TYPE_U8:
						case ESP_ZB_ZCL_ATTR_TYPE_S8:
						case ESP_ZB_ZCL_ATTR_TYPE_8BITMAP:
						case ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM:

							delta_ptr = &delta_8;
							break;
					}

					bool result = zbGateway.setClusterReportingExt(
					  &device, cluster_id, attribute_id, attribute_type, min_interval,
					  max_interval, delta_ptr, sync_cmd, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
					  1, manuf_specific, manuf_code);

					/*uint8_t cr_payload[8] = {0x00, 0x00, 0x00, 0x10, 0x05, 0x00, 0x3c, 0x00};
				esp_zb_lock_acquire(portMAX_DELAY);
				bool result = zbGateway.sendAPSDEDataRequestCmd(
					device.short_addr, 5, device.endpoint, cluster_id, 0x6, 8, 
					cr_payload, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 0, 0, 0, true);
				esp_zb_lock_release();*/


					if (result) {
						if (*zbGateway.getConfigReportStatusLastResult() == ESP_ZB_ZCL_STATUS_SUCCESS) {

							sprintf_P(
							  general_purpose_gui_buffer, "Configure reporting successful! "
							                              "<br>Attribute id is 0x%X, data type is %s(0x%X)<br>Min "
							                              "interval is %u(0x%x), max interval is %u(0x%X)<br>"
							                              "Delta is %u(0x%X)",
							  attribute_id, getZigbeeDataTypeName(attribute_type), attribute_type, min_interval, min_interval,
							  max_interval, max_interval, delta, delta);

							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  general_purpose_gui_buffer);
						} else {
							sprintf_P(
							  general_purpose_gui_buffer, "Configure reporting failed! <br>"
							                              "Status = %s(0x%02X)<br>Attribute id = 0x%04X<br>",
							  esp_zb_zcl_status_to_name(
							    *zbGateway.getConfigReportStatusLastResult()),
							  *zbGateway.getConfigReportStatusLastResult(), attribute_id);

							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  general_purpose_gui_buffer);
						}
					} else {
						if (sync_cmd)
							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  device_query_failed_str);
						else
							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  device_async_query_str);
					}
				}
				break;

			case GUI_CB_WRITE_ATTR_FLAG:
				{  //write attribute

					void *value = nullptr;

					uint8_t write_mask;
					uint16_t write_mask_16;
					uint32_t write_mask_32;

					uint16_t attribute_size =
					  ESPUI.getControl(
					         clusters_attributes_table[device_attribute_size_number])
					    ->getValueInt();

					if (attribute_size > MAX_ZIGBEE_PAYLOAD_SIZE) {

						updateLabel_P(
						  clusters_attributes_table[device_read_attribute_label],
						  device_query_attr_size_error_str);
						return;
					}

					uint8_t write_attribute_payload[attribute_size];

					const char *attribute_value = ESPUI.getControl(
					                                     clusters_attributes_table[device_attribute_value_text])
					                                ->getValueCstr();

					log_i(
					  "attribute_value = %s, length = %u", attribute_value,
					  strlen(attribute_value));

					if ((attribute_type >= ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING) && (attribute_type <= ESP_ZB_ZCL_ATTR_TYPE_BAG)) {

						if ((strlen(attribute_value) / 2) != attribute_size) {

							updateLabel_P(
							  clusters_attributes_table[device_read_attribute_label],
							  device_query_attr_size_mismatch_str);
							return;
						}

						char byte_str[3];
						byte_str[2] = '\0';

						memset(write_attribute_payload, 0, attribute_size);

						for (int i = 0; i < attribute_size; i++) {

							memcpy(byte_str, attribute_value + (i * 2), 2);
							write_attribute_payload[i] = strtoul(byte_str, nullptr, 16);
							log_i(
							  "write_attribute_payload[%u] = %u(0x%02X)", i,
							  write_attribute_payload[i], write_attribute_payload[i]);
						}

						value = write_attribute_payload;
					} else {

						switch (attribute_size) {

							case 1:
								{
									write_mask = strtoul(attribute_value, nullptr, 0);
									value = &write_mask;
								}
								break;

							case 2:
								{
									write_mask_16 = strtoul(attribute_value, nullptr, 0);
									value = &write_mask_16;
								}
								break;

							case 4:
								{
									write_mask_32 = strtoul(attribute_value, nullptr, 0);
									value = &write_mask_32;
								}
								break;
						}
					}

					if (value) {

						bool result = zbGateway.sendAttributeWriteExt(
						  &device, cluster_id, attribute_id,
						  (esp_zb_zcl_attr_type_t)attribute_type, attribute_size, value,
						  sync_cmd, manuf_specific, manuf_code, false,
						  ESP_ZB_AF_HA_PROFILE_ID);

						if (result) {
							if (*zbGateway.getWriteAttrStatusLastResult() == ESP_ZB_ZCL_STATUS_SUCCESS) {

								sprintf_P(
								  general_purpose_gui_buffer, "Write attribute successful! <br>"
								                              "Attribute id   = 0x%04X<br>Attribute type = %s(0x%02X)<br>"
								                              "Attribute size = %u(0x%04X)",
								  attribute_id,
								  getZigbeeDataTypeName(attribute_type), attribute_type,
								  attribute_size, attribute_size);

								updateLabel_P(
								  clusters_attributes_table[device_read_attribute_label],
								  general_purpose_gui_buffer);
							} else {

								sprintf_P(
								  general_purpose_gui_buffer, "Write attribute failed! <br>"
								                              "Status = %s(0x%02X)<br>Attribute id = 0x%04X<br>"
								                              "Attribute type = %s(0x%04X)<br>Attribute size = %u(0x%04X)",
								  esp_zb_zcl_status_to_name(
								    *zbGateway.getWriteAttrStatusLastResult()),
								  *zbGateway.getWriteAttrStatusLastResult(),
								  *zbGateway.getWriteAttrAttributeIdLastResult(),
								  getZigbeeDataTypeName(attribute_type), attribute_type,
								  attribute_size, attribute_size);

								updateLabel_P(
								  clusters_attributes_table[device_read_attribute_label],
								  general_purpose_gui_buffer);
							}
						} else {
							if (sync_cmd)
								updateLabel_C(
								  clusters_attributes_table[device_read_attribute_label],
								  device_query_failed_str);
							else
								updateLabel_C(
								  clusters_attributes_table[device_read_attribute_label],
								  device_async_query_str);
						}
					}
				}
				break;

			case GUI_CB_CUSTOM_CMD_FLAG:
				{  //custom command

					uint16_t payload_size = ESPUI.getControl(
					                               clusters_attributes_table[device_attribute_size_number])
					                          ->getValueInt();

					if (payload_size > MAX_ZIGBEE_PAYLOAD_SIZE) {
						updateLabel_C(
						  clusters_attributes_table[device_read_attribute_label],
						  device_query_attr_size_error_str);
						return;
					}

					uint8_t custom_cmd_payload[payload_size];

					const char *payload_value = ESPUI.getControl(
					                                   clusters_attributes_table[device_attribute_value_text])
					                              ->getValueCstr();

					log_i(
					  "payload_value = %s, length = %u", payload_value,
					  strlen(payload_value));

					//if ((attribute_type >= ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING) && (attribute_type <= ESP_ZB_ZCL_ATTR_TYPE_BAG))  {
					if (true) {
						if (payload_size > 0) {

							memset(custom_cmd_payload, 0, payload_size);

							if (strlen(payload_value) == (payload_size * 2)) {

								// hex bytes, as before
								char byte_str[3];
								byte_str[2] = '\0';

								for (int i = 0; i < payload_size; i++) {

									memcpy(byte_str, payload_value + (i * 2), 2);
									*(custom_cmd_payload + i) = strtoul(byte_str, nullptr, 16);  //here hex base must be explicit
									log_i("custom_cmd_payload[%u] = %u(0x%02X)",
									      i, *(custom_cmd_payload + i), *(custom_cmd_payload + i));
								}
							} else {

								// number for 1..4 byte types (e.g. picked from the values
								// list), sent little-endian like any ZCL number
								char *end_ptr = nullptr;
								uint32_t numeric_value = strtoul(payload_value, &end_ptr, 0);

								if ((payload_size > 4) || (end_ptr == payload_value) ||
								    (*end_ptr != '\0')) {
									updateLabel_C(
									  clusters_attributes_table[device_read_attribute_label],
									  device_query_attr_size_mismatch_str);
									return;
								}

								for (int i = 0; i < payload_size; i++)
									*(custom_cmd_payload + i) = (numeric_value >> (8 * i)) & 0xFF;

								log_i("custom_cmd_payload numeric %lu (0x%lX), size %u",
								      numeric_value, numeric_value, payload_size);
							}
						} else
							log_i("Payload size equals 0");
					} else {

						updateLabel_C(
						  clusters_attributes_table[device_read_attribute_label],
						  "Invalid data type for custom command!");
						return;
					}
					if (true) {

						if (cluster_id == 0xEF00) {

							custom_cmd_tsn = (((uint16_t)(*custom_cmd_payload)) << 8) + (*(custom_cmd_payload + 1));
							Tuya_custom_cmd_dp = *(custom_cmd_payload + 2);
							current_Tuya_payload_label = clusters_attributes_table[device_Tuya_payload_label];
						}

						bool result = zbGateway.sendCustomClusterCmd(
						  &device, cluster_id, attribute_id,
						  (esp_zb_zcl_attr_type_t)attribute_type,
						  payload_size, custom_cmd_payload, sync_cmd,
						  ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
						  1, manuf_specific, manuf_code);

						if (result) {

							if (*zbGateway.getCustomCmdStatusLastResult() == ESP_ZB_ZCL_STATUS_SUCCESS) {


								sprintf_P(general_purpose_gui_buffer,
								          "Custom command successful! <br>"
								          "Command id   = 0x%04X<br>"
								          "Data type = %s(0x%02X)<br>"
								          "Payload size = %u(0x%04X)",
								          attribute_id,
								          getZigbeeDataTypeName(attribute_type),
								          attribute_type,
								          payload_size,
								          payload_size);

								updateLabel_P(
								  clusters_attributes_table[device_read_attribute_label],
								  general_purpose_gui_buffer);
							} else {

								sprintf_P(
								  general_purpose_gui_buffer, "Custom command failed! <br>"
								                              "Status = %s(0x%02X)<br>Command id = 0x%04X<br>"
								                              "Data type = %s(0x%04X)<br>Payload size = %u(0x#04X)",
								  esp_zb_zcl_status_to_name(*zbGateway.getCustomCmdStatusLastResult()),
								  *zbGateway.getCustomCmdStatusLastResult(),
								  *zbGateway.getCustomCmdRespToCmdLastResult(),
								  getZigbeeDataTypeName(attribute_type), attribute_type,
								  payload_size, payload_size);

								updateLabel_P(clusters_attributes_table[device_read_attribute_label],
								              general_purpose_gui_buffer);
							}
						} else {
							if (sync_cmd)
								updateLabel_C(clusters_attributes_table[device_read_attribute_label],
								              device_query_failed_str);
							else
								updateLabel_C(clusters_attributes_table[device_read_attribute_label],
								              device_async_query_str);
						}
					}
					/*if (custom_cmd_payload) 
					free(custom_cmd_payload);*/
				}
				break;


			case GUI_CB_BIND_CLUSTER_FLAG:

				zbGateway.bindDeviceCluster(&device, cluster_id);
				break;


			case GUI_CB_BIND_CLUSTER_2_FLAG:

				zbGateway.bindDeviceCluster2(&device, cluster_id);
				break;
		}
	}
}

/*****************************************************************************/

size_t Z2S_onFillOTABuffer(
	uint8_t *ota_buffer, uint32_t ota_offset, uint8_t size) {

	if (ota_buffer == nullptr) {  //for status report

		if (size == ESP_ZB_ZCL_OTA_UPGRADE_SERVER_ABORTED) {
			ota_image_activity_ms = 0;
			updateLabel_P(
			  zigbee_ota_status_label, "OTA file transmission aborted");
		}
		if (size == ESP_ZB_ZCL_OTA_UPGRADE_SERVER_END) {
			ota_image_activity_ms = 0;
			updateLabel_P(
			  zigbee_ota_status_label, "OTA file transmission finished");
		}
		return 0;
	}

	uint32_t activity_ms = millis();
	ota_image_activity_ms = activity_ms ? activity_ms : 1;  // 0 = idle

	if (ota_offset == 0) {

		ota_image_last_update_ms = millis();
		updateLabel_P(
		  zigbee_ota_status_label, "OTA file transmission started");
	}

	if (Z2S_initLittleFs()) {

		size_t bytes_read = Z2S_loadBufferFromFile(
		  Z2S_ZIGBEE_OTA_FILE, ota_offset, size, ota_buffer);

		Z2S_endLittleFs();

		if (ota_offset - ota_image_last_offset > 1024) {

			char progress_str[128];

			uint32_t ota_etc_time_secs =
			  ((millis() - ota_image_last_update_ms) / 1000) * ((ota_image_size - ota_offset) / 1024);

			uint32_t ota_etc_hour = ota_etc_time_secs / 3600;
			uint32_t ota_etc_min = (ota_etc_time_secs - (ota_etc_hour * 3600)) / 60;
			uint32_t ota_etc_sec = ota_etc_time_secs % 60;

			sprintf(
			  progress_str, "OTA progress: %lu/%lu, ETC: %02uh:%02um:%02us",
			  ota_offset, ota_image_size, ota_etc_hour, ota_etc_min, ota_etc_sec);

			ESPUI.updateLabel(zigbee_ota_status_label, progress_str);

			ota_image_last_offset = ota_offset;
			ota_image_last_update_ms = millis();
		}
		return bytes_read;
	} else
		log_e("Z2S_initLittleFs() failed!");
	return 0;
}

/*****************************************************************************/

void startDeviceOTACallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(gui_cmd_start_device_ota_callback);
}

/*****************************************************************************/

void startDeviceOTAMain() {

	int32_t selected_slot = ESPUI.getControl(device_selector)->getValueInt();
	if (selected_slot < 0)
		return;

	uint8_t device_slot = (uint8_t)selected_slot;

	esp_zb_ieee_addr_t target_ieee = {};
	{
		Z2S_DevicesLock lock;
		Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
		if (!z2s_device)
			return;
		memcpy(
			target_ieee, z2s_device->getDeviceIeeeAddress(), sizeof(esp_zb_ieee_addr_t));
	}

	uint8_t esp_zb_ota_image_header[64] = {};

	Z2S_initLittleFs();

	size_t bytes_read = Z2S_loadBufferFromFile(
	  Z2S_ZIGBEE_OTA_FILE, 0, sizeof(esp_zb_ota_image_header),
	  esp_zb_ota_image_header);

	Z2S_endLittleFs();

	if (bytes_read == 0) {
		log_e("OTA file missing");
		updateLabel_P(
		  zigbee_ota_status_label,
		  "No Zigbee OTA file uploaded - upload it in Gateway Update Center");
		return;
	}

	if (bytes_read < sizeof(esp_zb_ota_image_header_t)) {
		log_e("OTA file truncated (%u bytes)", (unsigned)bytes_read);
		updateLabel_P(
		  zigbee_ota_status_label, "Zigbee OTA file is truncated - upload it again");
		return;
	}

	if (((esp_zb_ota_image_header_t *)esp_zb_ota_image_header)->upgrade_file_id !=
	    OTA_UPGRADE_FILE_MAGIC_VALUE) {
		log_e("OTA file header not recognised");
		updateLabel_P(
		  zigbee_ota_status_label, "Uploaded file is not a Zigbee OTA image");
		return;
	}

	zbGateway.onFillOTABuffer(Z2S_onFillOTABuffer);

	ota_image_size =
	  ((esp_zb_ota_image_header_t *)esp_zb_ota_image_header)->image_size;

	ota_image_last_offset = 0;

	log_i("ota_image_size = %lu", ota_image_size);

	if (zbGateway.sendOTAUpgradeServerNotifyRequest(
	      target_ieee, esp_zb_ota_image_header, nullptr) == ESP_OK) {

		log_i("%s", OTA_server_notify_success_str);
		updateLabel_P(zigbee_ota_status_label, OTA_server_notify_success_str);
	} else {

		log_i("%s", OTA_server_notify_failure_str);
		updateLabel_P(zigbee_ota_status_label, OTA_server_notify_failure_str);
	}
}

/*****************************************************************************/

void removeDeviceCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(gui_cmd_remove_zbdevice, (int32_t)param);
}

void removeDeviceCallbackCmd(int32_t remove_flag) {

	char general_purpose_gui_buffer[512] = {};

	int32_t selected_slot = ESPUI.getControl(device_selector)->getValueInt();
	bool restart_required = false;

	switch ((uint32_t)remove_flag) {

		case GUI_CB_SINGLE_FLAG:
			{
				if (selected_slot < 0)
					return;

				uint8_t device_slot = (uint8_t)selected_slot;

				if (Z2S_removeZbDevice(device_slot)) {

					snprintf_P(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "Device #%02u removed! Restarting...", device_slot);

					restart_required = true;
				} else
					snprintf_P(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "Device #%02u removal failed! Error saving ZB devices table!",
					  device_slot);
			}
			break;

		case GUI_CB_WITH_CHANNELS_FLAG:
			{
				if (selected_slot < 0)
					return;

				uint8_t device_slot = (uint8_t)selected_slot;

				if (Z2S_removeZbDeviceWithAllChannels(device_slot)) {

					snprintf_P(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "Device #%02u and it's all channels removed! Restarting...",
					  device_slot);
					restart_required = true;
				} else
					snprintf_P(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "Device #%02u or some of it's channels removal failed! "
					  "Error saving one of devices table!",
					  device_slot);
			}
			break;

		case GUI_CB_ALL_FLAG:
			{
				if (remove_all_devices_counter == 0) {

					if (Z2S_removeAllZbDeviceWithAllChannels()) {
						snprintf_P(
						  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
						  "All devices with channels removed! Restarting...");
						restart_required = true;
					} else
						snprintf_P(
						  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
						  "Devices removal failed! Error saving ZB devices table!");
				} else {

					snprintf_P(
					  general_purpose_gui_buffer, sizeof(general_purpose_gui_buffer),
					  "Press this button %s more to remove all devices",
					  (remove_all_devices_counter == 2) ? "twice" : "once");
					remove_all_devices_counter--;
				}
			}
			break;

		default:
			return;
	}

	updateLabel_P(device_status_label, general_purpose_gui_buffer);

	if (restart_required)
		SuplaDevice.scheduleSoftRestart(1000);
}



void removeChannelCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(gui_cmd_remove_local_channel);
}

void removeChannelCallbackCmd() {

	char general_purpose_gui_buffer[512] = {};

	if (ESPUI.getControl(channel_selector)->getValueInt() >= 0) {

		uint8_t channel_slot = ESPUI.getControl(channel_selector)->getValueInt();

		Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);

		bool is_zigbee_channel = (z2s_core->getZ2SLocalChannelType() == 0);

		if (is_zigbee_channel) {

			sprintf_P(
			  general_purpose_gui_buffer, "Single channel removal is depreciated "
			                              "- use SKIP_SUBDEVICE_REGISTRATION flag");

			updateLabel_P(channel_status_label, general_purpose_gui_buffer);
		} else {

			uint8_t channel_number = z2s_core->getZ2SChannelNumber();
			uint8_t group_id = z2s_core->getLocalGroupId();

			if (group_id) {

				// local sensor group: all its channels go together, the same
				// way Supla Cloud deletes all channels of a subdevice
				std::vector<int16_t> group_slots;
				for (Z2S_Core *core : Z2S_Cores) {
					if (core && (core->getLocalGroupId() == group_id))
						group_slots.push_back(core->getZ2SChannelIndex());
				}

				uint8_t removed = 0;
				for (int16_t slot : group_slots) {
					if (Z2S_removeChannel(slot))
						removed++;
				}

				sortChannelsSelectors();

				sprintf_P(
				  general_purpose_gui_buffer, "Local sensor (%u channels, first "
				  "#%02u) with all actions removed.", removed, channel_number);

				updateLabel_P(channel_status_label, general_purpose_gui_buffer);
			} else if (Z2S_removeChannel(channel_slot)) {

				sortChannelsSelectors();

				sprintf_P(
				  general_purpose_gui_buffer, "Local channel #%02u with all "
				  "actions removed.", channel_number);

				updateLabel_P(channel_status_label, general_purpose_gui_buffer);
			} else {

				sprintf_P(
				  general_purpose_gui_buffer, "Local channel %s can't be removed.",
				  z2s_core->getZ2SChannelName());
				updateLabel_P(channel_status_label, general_purpose_gui_buffer);
			}
		}
	}
}

void pairingSwitcherCallback(BasicControl *sender, int type, void *param) {


	switch ((uint32_t)param) {

		case GUI_CB_PAIRING_FLAG:
			{  //open network

				if (type == S_ACTIVE)
					Zigbee.openNetwork(180);
				else {
					if (Zigbee.isNetworkOpen())
						Zigbee.openNetwork(0);  //ESPUI.updateNumber(pairing_mode_switcher, 1);
				}
			}
			break;


		case GUI_CB_FORCE_LEAVE_FLAG:
			{

				if (type == S_ACTIVE)
					force_leave_global_flag = true;
				else
					force_leave_global_flag = false;
			}
			break;
	}
}

void generalZigbeeCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		switch ((uint32_t)param) {


			case GUI_CB_PAIRING_FLAG:
				{  //open network

					Zigbee.openNetwork(180);
				}
				break;


			case GUI_CB_FACTORY_FLAG:
				{  //factory reset

					if (ESPUI.getControl(factory_reset_switcher)->getValueInt() > 0)
						Zigbee.factoryReset();
				}
				break;


			case GUI_CB_GET_TX_FLAG:
				{  //read TX power

					int8_t zb_tx_power;
					esp_zb_get_tx_power(&zb_tx_power);

					log_i("get tx power %d", zb_tx_power);

					ESPUI.updateNumber(zigbee_tx_power_number, zb_tx_power);
				}
				break;

			case GUI_CB_SET_TX_FLAG: {  //update TX power

				int8_t zb_tx_power = ESPUI.getControl(
					zigbee_tx_power_number)->getValueInt();

				log_i("TX power %d", zb_tx_power);
				if ((zb_tx_power >= -24) && (zb_tx_power <= 20))
					esp_zb_set_tx_power(zb_tx_power);
				else
					ESPUI.updateNumber(zigbee_tx_power_number, 0);
			} break;


			case GUI_CB_GET_PC_FLAG: {  //read channel and last change result

					char label_buf[160] = {};

					if (!Zigbee.started()) {

						uint32_t zb_primary_channel;

						if (Supla::Storage::ConfigInstance()->getUInt32(
						      Z2S_ZIGBEE_PRIMARY_CHANNEL, &zb_primary_channel)) {

							for (uint8_t i = 11; i <= 26; i++)
								if (zb_primary_channel & (1UL << i))
									ESPUI.updateNumber(zigbee_primary_channel_text, i);
						}
						ESPUI.updateLabel(zigbee_primary_channel_label, empty_str);
						break;
					}

					uint8_t current_channel = 0, target_channel = 0;
					zigbee_channel_change_state_t state =
					  Zigbee.getChannelChangeState(&current_channel, &target_channel);

					ESPUI.updateNumber(zigbee_primary_channel_text, current_channel);

					{
						Z2S_LOCAL_BUF(char, info_buf, 1024, 768);
						refreshGatewayGeneralInfoOnChannelChange(info_buf, 768);
					}

					switch (state) {

						case ZB_CH_CHANGE_PENDING:
						case ZB_CH_CHANGE_RETRY:
							snprintf(label_buf, sizeof(label_buf),
							  "Change to channel %u in progress...", target_channel);
							break;

						case ZB_CH_CHANGE_DONE:
							snprintf(label_buf, sizeof(label_buf),
							  "Network is on channel %u - change done.", current_channel);
							break;

						case ZB_CH_CHANGE_FAILED:
							snprintf(label_buf, sizeof(label_buf),
							  "<span style='color:#f87171'><b>Change to channel %u FAILED"
							  "</b> - coordinator still on channel %u.</span>",
							  target_channel, current_channel);
							break;

						case ZB_CH_CHANGE_UNSUPPORTED:
							snprintf(label_buf, sizeof(label_buf),
							  "Channel %u. C6 NCP firmware too old for channel change "
							  "- update NCP.", current_channel);
							break;

						default:
							break;
					}
					ESPUI.updateLabel(zigbee_primary_channel_label, label_buf);
				}
				break;


			case GUI_CB_SET_PC_FLAG: {  //change channel (press twice to confirm)

					static uint8_t  confirm_channel = 0;
					static uint32_t confirm_ms      = 0;

					char label_buf[640] = {};

					int32_t new_channel = ESPUI.getControl(
					  zigbee_primary_channel_text)->getValueInt();

					if ((new_channel < 11) || (new_channel > 26)) {

						confirm_channel = 0;
						ESPUI.updateLabel(zigbee_primary_channel_label, empty_str);
						break;
					}

					if (!Zigbee.started()) {

						if (Supla::Storage::ConfigInstance()->setUInt32(
						      Z2S_ZIGBEE_PRIMARY_CHANNEL, (1UL << new_channel))) {

							Supla::Storage::ConfigInstance()->commit();
							snprintf_P(label_buf, sizeof(label_buf),
							  zigbee_channel_saved_str, (unsigned)new_channel);
							ESPUI.updateLabel(zigbee_primary_channel_label, label_buf);
						}
						break;
					}

					uint8_t current_channel = 0;
					zigbee_channel_change_state_t state =
					  Zigbee.getChannelChangeState(&current_channel, nullptr);

					if (state == ZB_CH_CHANGE_UNSUPPORTED) {

						ESPUI.updateLabel(zigbee_primary_channel_label,
						  "C6 NCP firmware too old for channel change - update NCP.");
						break;
					}

					if ((state == ZB_CH_CHANGE_PENDING) ||
					    (state == ZB_CH_CHANGE_RETRY)) {

						ESPUI.updateLabel(zigbee_primary_channel_label,
						  "Channel change already in progress - press Read.");
						break;
					}

					if (current_channel == new_channel) {

						confirm_channel = 0;
						snprintf(label_buf, sizeof(label_buf),
						  "Network is already on channel %u.", current_channel);
						ESPUI.updateLabel(zigbee_primary_channel_label, label_buf);
						break;
					}

					if ((confirm_channel != new_channel) ||
					    (millis() - confirm_ms > 30000)) {

						confirm_channel = new_channel;
						confirm_ms      = millis();
						snprintf_P(label_buf, sizeof(label_buf),
						  zigbee_channel_confirm_str,
						  (unsigned)current_channel, (unsigned)new_channel);
						ESPUI.updateLabel(zigbee_primary_channel_label, label_buf);
						break;
					}

					confirm_channel = 0;

					// keep a later network formation on the same channel
					if (Supla::Storage::ConfigInstance()->setUInt32(
					      Z2S_ZIGBEE_PRIMARY_CHANNEL, (1UL << new_channel)))
						Supla::Storage::ConfigInstance()->commit();

					if (Zigbee.changeChannel(new_channel)) {

						log_i("Zigbee channel change %u -> %u requested",
						      current_channel, (unsigned)new_channel);
						snprintf_P(label_buf, sizeof(label_buf),
						  zigbee_channel_started_str, (unsigned)new_channel);
					} else
						snprintf(label_buf, sizeof(label_buf),
						  "Channel change to %u refused - see log.", (unsigned)new_channel);

					ESPUI.updateLabel(zigbee_primary_channel_label, label_buf);
				}
				break;

			case GUI_CB_SET_INSTALLATION_CODE_FLAG: {

				const char *ieee_str = ESPUI.getControl(
 				  zigbee_installation_code_ieee_address)->getValueCstr();
 				const char *ic_str = ESPUI.getControl(
 				  zigbee_installation_code_str)->getValueCstr();

 				if (strlen(ieee_str) != 16) {
 					ESPUI.updateText(
 					  zigbee_installation_code_ieee_address,
 					  "Enter device IEEE address (16 characters), e.g. 56AB23BE90004560");
 					return;
 				}

 				if (strlen(ic_str) != 36) {
 					ESPUI.updateText(
 					  zigbee_installation_code_str,
 					  "Enter device installation code (36 characters), e.g. BC2356...");
 					return;
 				}

 				uint8_t device_ieee_addr[8];
 				uint8_t device_installation_code[18];

 				for (uint8_t i = 0; i < 8; i++) {
 					int hi = hexCharToNibble(ieee_str[2 * i]);
 					int lo = hexCharToNibble(ieee_str[2 * i + 1]);
 					if (hi < 0 || lo < 0) return;
 					device_ieee_addr[7 - i] = static_cast<uint8_t>((hi << 4) | lo);
 				}

 				for (uint8_t i = 0; i < 18; i++) {
 					int hi = hexCharToNibble(ic_str[2 * i]);
 					int lo = hexCharToNibble(ic_str[2 * i + 1]);
 					if (hi < 0 || lo < 0) return;
 					device_installation_code[i] = static_cast<uint8_t>((hi << 4) | lo);
 				}

 				esp_zb_secur_ic_add(
 				  device_ieee_addr, ESP_ZB_IC_TYPE_128, device_installation_code);
 			} break;


			case GUI_CB_CLEAR_INSTALLATION_CODES_FLAG: {

					esp_zb_secur_ic_remove_all_req();
			} break;
		}
	}
}

/*****************************************************************************/

void switchCallback(BasicControl *sender, int type, void *param) {

	if (sender->getValueInt() == 1)
		ESPUI.updateLabel(factory_reset_label, factory_reset_enabled_str);
	else
		ESPUI.updateLabel(factory_reset_label, factory_reset_disabled_str);
}

/*****************************************************************************/

void editDeviceCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(gui_cmd_edit_zbdevice_data, (int32_t)(uint32_t)param);
}

/*****************************************************************************/

void batteryCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(gui_cmd_edit_zbdevice_data, (int32_t)(uint32_t)param);
}

/*****************************************************************************/

void batterySwitcherCallback(BasicControl *sender, int type, void *param) {

	addGUICommand(gui_cmd_edit_zbdevice_data, (int32_t)(uint32_t)param);
}

/*****************************************************************************/

void editDeviceMain(uint32_t update_device_flag) {

	int32_t selected_slot = ESPUI.getControl(device_selector)->getValueInt();
	if (selected_slot < 0)
		return;

	uint8_t device_slot = (uint8_t)selected_slot;
	bool resort_selectors = false;

	{
		Z2S_DevicesLock lock;

		Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
		if (!device)
			return;

		switch (update_device_flag) {

			case GUI_CB_UPDATE_DEVICE_NAME_FLAG: {

				device->setDeviceLocalName(
				  ESPUI.getControl(device_name_text)->getValueCstr(), false);

				device->clearDeviceUserDataFlags(
				  ZBD_USER_DATA_FLAG_SUBDEVICE_REGISTERED, false);

				if (device->saveDeviceData()) {
					resort_selectors = true;
				}
			} break;

			case GUI_CB_BATTERY_VOLTAGE_MIN_FLAG: {

				device->setBatteryVoltageMin(
				  ESPUI.getControl(battery_voltage_min_number)->getValueInt(),
				  false);

				device->saveDeviceData();
			} break;

			case GUI_CB_BATTERY_VOLTAGE_MAX_FLAG: {

				device->setBatteryVoltageMax(
				  ESPUI.getControl(battery_voltage_max_number)->getValueInt(),
				  false);

				device->saveDeviceData();
			} break;

			case GUI_CB_DISABLE_VOLTAGE_MSG_FLAG: {

				if (ESPUI.getControl(disable_battery_voltage_msg_switcher)->getValueInt() != 0)
					device->setDeviceUserDataFlags(
					  ZBD_USER_DATA_FLAG_DISABLE_BATTERY_VOLTAGE_MSG, false);
				else
					device->clearDeviceUserDataFlags(
					  ZBD_USER_DATA_FLAG_DISABLE_BATTERY_VOLTAGE_MSG, false);

				device->saveDeviceData();
			} break;

			case GUI_CB_DISABLE_PERCENTAGE_MSG_FLAG: {

				if (ESPUI.getControl(disable_battery_percentage_msg_switcher)->getValueInt() != 0)
					device->setDeviceUserDataFlags(
					  ZBD_USER_DATA_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG, false);
				else
					device->clearDeviceUserDataFlags(
					  ZBD_USER_DATA_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG, false);

				device->saveDeviceData();
			} break;
		}
	}

	if (resort_selectors) {
		sortZbDevicesSelectors(device_slot);
	}
}

/*****************************************************************************/

uint32_t saveRemoteAddressData(uint8_t channel_slot) {

	const char *addr_cstr = ESPUI.getControl(param_1_text)->getValueCstr();
	Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);

	if (!addr_cstr || !z2s_core) {
		return REMOTE_ADDRESS_TYPE_IP4;
	}

	const char *mdns_pos = strstr(addr_cstr, "mdns://");

	if (mdns_pos != nullptr) {

		z2s_core->setChannelUserDataFlags(
			USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS, false);
		z2s_core->setMDNSName(addr_cstr);
	} 
	else {

		IPAddress ip;
		ip.fromString(addr_cstr);

		z2s_core->clearChannelUserDataFlags(
		  USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS, false);

		z2s_core->setRemoteIPAddress(ip);
	}

	return z2s_core->checkChannelUserDataFlags(
		USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS) ? REMOTE_ADDRESS_TYPE_MDNS : 
			REMOTE_ADDRESS_TYPE_IP4;
}

/*****************************************************************************/

uint8_t saveRemoteChannelData(uint8_t channel_slot) {

	Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);

	uint8_t Supla_remote_channel = ESPUI.getControl(
		param_2_text)->getValueInt();

	z2s_core->setSuplaRemoteChannel(Supla_remote_channel);

	return Supla_remote_channel;
}

/*****************************************************************************/

uint8_t saveSourceChannelData(uint8_t channel_slot) {

	Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);

	uint8_t Supla_source_channel = ESPUI.getControl(
	  param_3_number)->getValueInt();

	z2s_core->setSourceChannel(Supla_source_channel);

	return Supla_source_channel;
}

/*****************************************************************************/

uint8_t saveDestinationChannelData(uint8_t channel_slot) {

	Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);
	int32_t raw_dst = ESPUI.getControl(param_4_number)->getValueInt();
	uint8_t dst_ch = (raw_dst < 0 || raw_dst > 254) ? 0xFF : (uint8_t)raw_dst;

	z2s_core->setDestinationChannel(dst_ch);
	return dst_ch;
}
/*****************************************************************************/

void editChannelCallback(BasicControl *sender, int type, void *param) {

	if ((type == B_UP) || (type == S_VALUE))
		addGUICommand(gui_cmd_edit_channel_data, (uint32_t)param);
}

/*****************************************************************************/

static inline int32_t getParam2Int() {
	const char *cstr = ESPUI.getControl(param_2_text)->getValueCstr();
	return cstr ? static_cast<int32_t>(strtol(cstr, nullptr, 0)) : 0;
}

/*****************************************************************************/

void editChannelMain(uint32_t update_channel_flag) {

	if (ESPUI.getControl(channel_selector)->getValueInt() >= 0) {

		uint8_t channel_slot = ESPUI.getControl(channel_selector)->getValueInt();

		Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);

		switch (update_channel_flag) {


			case GUI_CB_UPDATE_CHANNEL_NAME_FLAG:
				{

					if (z2s_core->setZ2SChannelName(
					      ESPUI.getControl(channel_name_text)->getValueCstr(), true)) {

						sortChannelsSelectors(channel_slot);
					}
				}
				break;


			case GUI_CB_UPDATE_LOCAL_CHANNEL_FUNCTION_FLAG: {

				int16_t local_channel_function =
					ESPUI.getControl(local_channel_function_selector)->getValueInt();

				if (local_channel_function > 0) {

					if (z2s_core->getZ2SLocalChannelType() == 
							LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {

						auto *lah = static_cast<Supla::LocalActionHandlerWithTrigger *>(
							z2s_core->getZ2SElementPtr());

						if (lah) {

							lah->setLogicOperator(local_channel_function, true);
							ESPUI.updateNumber(param_2_text, lah->getLogicPinsNumber());
							updateChannelInfoLabel(channel_slot, false);
						}
					} 
					else if (z2s_core->getZ2SLocalChannelType() ==
					           LOCAL_CHANNEL_TYPE_CALC_GPM) {

						z2s_core->setZ2SLocalChannelFunc(local_channel_function);
						z2s_core->updateCalculatedGpmParams();
						updateChannelInfoLabel(channel_slot, false);
					}
					else if (z2s_core->getZ2SLocalChannelType() ==
					         LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY) {

						z2s_core->setZ2SLocalChannelFunc(local_channel_function, false);
						if ((local_channel_function == LOCAL_VIRTUAL_RELAY_FUNC_ASTABLE) &&
						    (z2s_core->getLocalVirtualRelayTOnMs() == 0) &&
						    (z2s_core->getLocalVirtualRelayTOffMs() == 0)) {
							z2s_core->setLocalVirtualRelayTOnMs(1000);
							z2s_core->setLocalVirtualRelayTOffMs(1000);
							z2s_core->setLocalVirtualRelayCycleLimit(0);
						}
						z2s_core->saveChannelData();
						z2s_core->updateLocalVirtualRelayParams();
						updateChannelInfoLabel(channel_slot, false);
					}
					else if (z2s_core->getZ2SLocalChannelType() ==
					         LOCAL_CHANNEL_TYPE_CALC_THERMOMETER) {

						z2s_core->setZ2SLocalChannelFunc(local_channel_function);
						auto *ct = static_cast<Supla::Sensor::CalculatedThermometer *>(
							z2s_core->getZ2SElementPtr());
						if (ct) {
							ct->readSourceParameterValue();
						}
						updateChannelInfoLabel(channel_slot, false);
					} 
#if Z2S_ENABLE_SUPLAN
					else if (z2s_core->getZ2SLocalChannelType() ==
					         LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE) {

						z2s_core->setZ2SLocalChannelFunc(local_channel_function);
						if (auto *remote = getSupLanRemotePtr(
								z2s_core->getZ2SChannelNumber()))
							remote->applySettings();
						showSupLanRemoteStatus(channel_slot);
					}
#endif
					else {
						z2s_core->setZ2SLocalChannelFunc(local_channel_function);
					}
				}
			} break;


			case GUI_CB_UPDATE_PARAM_1_FLAG: {

				switch (z2s_core->getZ2SChannelType()) {


					case SUPLA_CHANNELTYPE_LOCALCHANNEL: {

						switch (z2s_core->getZ2SLocalChannelType()) {

							
							case LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY: {

								long vrelay_params[3] = {0, 0, 0};
								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									vrelay_params, 3);

								switch (params_found) {
									case 3:
										z2s_core->setLocalVirtualRelayCycleLimit(
											vrelay_params[2] < 0 ? 0 : vrelay_params[2]);
										[[fallthrough]];
									case 2:
										z2s_core->setLocalVirtualRelayTOffMs(
											vrelay_params[1] < 0 ? 0 : vrelay_params[1]);
										[[fallthrough]];
									case 1:
										z2s_core->setLocalVirtualRelayTOnMs(
											vrelay_params[0] < 0 ? 0 : vrelay_params[0]);
										z2s_core->saveChannelData();
										z2s_core->updateLocalVirtualRelayParams();
										updateChannelInfoLabel(channel_slot, false);
										break;
									default:
										break;
								}
							} break;


							case LOCAL_CHANNEL_TYPE_REMOTE_RELAY:
							case LOCAL_CHANNEL_TYPE_REMOTE_THERMOMETER:
							case LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER:
							case LOCAL_CHANNEL_TYPE_CALC_THERMOMETER:

								saveRemoteAddressData(channel_slot);
							break;


#if Z2S_ENABLE_SUPLAN
							case LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE: {

								auto *remote = getSupLanRemotePtr(
									z2s_core->getZ2SChannelNumber());
								const char *id_cstr = 
									ESPUI.getControl(param_1_text)->getValueCstr();

								if (remote && id_cstr)
									remote->setCloudId(strtoul(id_cstr, nullptr, 10));

								showSupLanRemoteStatus(channel_slot);
							} break;
#endif


							case LOCAL_CHANNEL_TYPE_HTTP_BINARY: {

								channel_extended_data_http_binary_t hb_data = {};
								const char *url_cstr =ESPUI.getControl(
									param_1_text)->getValueCstr();

								if (url_cstr) {
										
									strncpy(
										hb_data.url, url_cstr, sizeof(hb_data.url) - 1);
										hb_data.url[sizeof(hb_data.url) - 1] = '\0';
								}

								z2s_core->saveChannelExtendedData(
									CHANNEL_EXTENDED_DATA_TYPE_HTTP_BINARY, 
									(uint8_t *)&hb_data);
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_RELAY: {

									z2s_core->setLocalRelayGpioPin(
										ESPUI.getControl(param_1_text)->getValueInt(), true);

									z2s_core->updateLocalRelayParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_HVAC: {

								z2s_core->setLocalHvacGpioPin(
									ESPUI.getControl(param_1_text)->getValueInt(), true);

								z2s_core->updateLocalHvacParams();
							} break;

							case LOCAL_CHANNEL_TYPE_GPIO_BINARY: {

								z2s_core->setLocalBinaryGpioPin(
									ESPUI.getControl(param_1_text)->getValueInt(), true);

								z2s_core->updateLocalBinaryParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_DS18B20: {

								uint8_t parsedBytes[8] = { 0 };

								if (hexToBytes(ESPUI.getControl(
											param_1_text)->getValueCstr(), parsedBytes)) {

									z2s_core->setLocalDS18B20Address(parsedBytes, true);

									z2s_core->updateLocalDs18b20Params();
								}
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_HCSR04: {

								long hcsr04_params[6];

								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									hcsr04_params, 6);

								switch (params_found) {
									case 6:
										z2s_core->setLocalHCSR04MaxOut(hcsr04_params[5]);
										[[fallthrough]];
									case 5:
										z2s_core->setLocalHCSR04MinOut(hcsr04_params[4]);
										[[fallthrough]];
									case 4:
										z2s_core->setLocalHCSR04MaxIn(hcsr04_params[3]);
										[[fallthrough]];
									case 3:
										z2s_core->setLocalHCSR04MinIn(hcsr04_params[2]);
										[[fallthrough]];
									case 2:
										z2s_core->setLocalHCSR04EchoPin(hcsr04_params[1]);
										[[fallthrough]];
									case 1:
										z2s_core->setLocalHCSR04TrigPin(hcsr04_params[0]);
										[[fallthrough]];
										z2s_core->saveChannelData();
										z2s_core->updateLocalHcsr04Params();
									default: break;
								}
							} break;


							case LOCAL_CHANNEL_TYPE_I2C_BME280:
							case LOCAL_CHANNEL_TYPE_I2C_BMP280:
							case LOCAL_CHANNEL_TYPE_I2C_BME680:
							case LOCAL_CHANNEL_TYPE_I2C_SCD4X:
							case LOCAL_CHANNEL_TYPE_I2C_AHTX0:
							case LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280: {
									
								long i2c_params[2];
								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									i2c_params, 2);

								if (params_found == 2) {
									z2s_core->setLocalI2CGroupSdaPin(i2c_params[0]);
									z2s_core->setLocalI2CGroupSclPin(i2c_params[1]);
									z2s_core->saveChannelData();
									z2s_core->updateLocalI2CGroupParams();
								}
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_SHT3X: {
									
								long sht3x_params[2];
								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									sht3x_params, 2);

								if (params_found == 2) {
									z2s_core->setLocalSHT3xSdaPin(sht3x_params[0]);
									z2s_core->setLocalSHT3xSclPin(sht3x_params[1]);
									z2s_core->saveChannelData();
									z2s_core->updateLocalSHT3xParams();
								}
							} break;


							
							case LOCAL_CHANNEL_TYPE_GPIO_SHT4X: {
									
								long sht4x_params[2];
								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									sht4x_params, 2);

								if (params_found == 2) {
									z2s_core->setLocalSHT4xSdaPin(sht4x_params[0]);
									z2s_core->setLocalSHT4xSclPin(sht4x_params[1]);
									z2s_core->saveChannelData();
									z2s_core->updateLocalSHT4xParams();
								}
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_BH1750: {
									
								long bh1750_params[2];
								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									bh1750_params, 2);

								if (params_found == 2) {
									z2s_core->setLocalBH1750SdaPin(bh1750_params[0]);
									z2s_core->setLocalBH1750SclPin(bh1750_params[1]);
									z2s_core->saveChannelData();
									z2s_core->updateLocalBH1750Params();
								}
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_MAX44009: {
									
								long max44009_params[2];
								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									max44009_params, 2);

								if (params_found == 2) {
									z2s_core->setLocalMAX44009SdaPin(max44009_params[0]);
									z2s_core->setLocalMAX44009SclPin(max44009_params[1]);
									z2s_core->saveChannelData();
									z2s_core->updateLocalMAX44009Params();
								}
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_ADC: {

								z2s_core->setLocalAdcPin(
									ESPUI.getControl(param_1_text)->getValueInt(), true);
								z2s_core->updateLocalAdcParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_PWM: {

								long pwm_params[4];
								size_t params_found = parseCsvNumbers(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									pwm_params, 4);

								switch (params_found) {
									case 4:
										z2s_core->setLocalPwmMaxDuty(pwm_params[3]);
										[[fallthrough]];
									case 3:
										z2s_core->setLocalPwmMinDuty(pwm_params[2]);
										[[fallthrough]];
									case 2:
										z2s_core->setLocalPwmFreqHz(pwm_params[1]);
										[[fallthrough]];
									case 1:
										z2s_core->setLocalPwmGpioPin(pwm_params[0]);
										z2s_core->saveChannelData();
										z2s_core->updateLocalPwmParams();
										break;
									default:
										break;
								}
							} break;


							case LOCAL_CHANNEL_TYPE_CALC_GPM: {

								float cgpm_params[4] = {0.0f, 0.0f, 0.0f, 0.0f};
								
								size_t params_found = parseCsvFloats(
									ESPUI.getControl(param_1_text)->getValueCstr(),
									cgpm_params, 4);

								switch (params_found) {
									case 4:
										z2s_core->setCalculatedGpmParam4(cgpm_params[3]);
										[[fallthrough]];
									case 3:
										z2s_core->setCalculatedGpmParam3(cgpm_params[2]);
										[[fallthrough]];
									case 2:
										z2s_core->setCalculatedGpmParam2(cgpm_params[1]);
										[[fallthrough]];
									case 1: {
										z2s_core->setCalculatedGpmParam1(cgpm_params[0]);
										z2s_core->saveChannelData();

										auto *cgpm = static_cast<Supla::Sensor::CalculatedGPM *>(
											z2s_core->getZ2SElementPtr());
										if (cgpm)
											cgpm->onParamsUpdated(false);
										updateChannelInfoLabel(channel_slot, false);
									} break;
									
									default:
									break;
								}
							} break;
						}
					} break; //LCHT 

					case SUPLA_CHANNELTYPE_THERMOMETER:
					case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR: {

						saveRemoteAddressData(channel_slot);
					} break;


					case SUPLA_CHANNELTYPE_HVAC:

						updateHvacFixedCalibrationTemperature(
							channel_slot, ESPUI.getControl(param_1_text)->getValueInt());
					break;


					default: {

						z2s_core->setChannelUserData1(
							ESPUI.getControl(param_1_text)->getValueInt());
					} break;
				} //CHT
			} break;

			case GUI_CB_UPDATE_PARAM_2_FLAG: {

				switch (z2s_core->getZ2SChannelType()) {


					case SUPLA_CHANNELTYPE_LOCALCHANNEL: {

						switch (z2s_core->getZ2SLocalChannelType()) {


							case LOCAL_CHANNEL_TYPE_ACTION_HANDLER: {

								auto *lah =
									static_cast<Supla::LocalActionHandlerWithTrigger *>(
										z2s_core->getZ2SElementPtr());

								if (lah) {
									
									int32_t requested_pins = getParam2Int();

									uint8_t clamped_pins =
										(requested_pins < 0) ? 0 :
										((requested_pins > 32) ? 32 : (uint8_t)requested_pins);

									lah->setLogicPinsNumber(clamped_pins, true);
									ESPUI.updateNumber(
										param_2_text, lah->getLogicPinsNumber());
									updateChannelInfoLabel(channel_slot, false);
								}
							} break;


							case LOCAL_CHANNEL_TYPE_REMOTE_RELAY:
							case LOCAL_CHANNEL_TYPE_REMOTE_THERMOMETER:
							case LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER:
							case LOCAL_CHANNEL_TYPE_CALC_THERMOMETER:

								saveRemoteChannelData(channel_slot);
							break;


#if Z2S_ENABLE_SUPLAN
							case LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE: {

								// an empty field is off, not channel 0
								const char *channel_cstr =
									ESPUI.getControl(param_2_text)->getValueCstr();
								char *end = nullptr;
								const long forward_channel = 
									channel_cstr ? strtol(channel_cstr, &end, 10) : -1;

								z2s_core->setSupLanRemoteForwardChannel(
									(end == channel_cstr) ? -1 : forward_channel, true);
								updateChannelInfoLabel(channel_slot, false);
							} break;
#endif


							case LOCAL_CHANNEL_TYPE_GPIO_RELAY: {

								z2s_core->setLocalRelayHighIsOn(getParam2Int(), true);

								z2s_core->updateLocalRelayParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_HVAC: {

								z2s_core->setLocalHvacHighIsOn(getParam2Int(), true);

								z2s_core->updateLocalHvacParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_BINARY: {

								z2s_core->setLocalBinaryInvertLogic(getParam2Int(), true);

								z2s_core->updateLocalBinaryParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_DS18B20: {

								z2s_core->setLocalDS18B20GpioPin(getParam2Int(), true);

								z2s_core->updateLocalDs18b20Params();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_SHT3X: {

								z2s_core->setLocalSHT3xAddress(getParam2Int(), true);
								z2s_core->updateLocalSHT3xParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_BH1750: {

								z2s_core->setLocalBH1750Address(getParam2Int(), true);
								z2s_core->updateLocalBH1750Params();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_MAX44009: {

								z2s_core->setLocalMAX44009Address(getParam2Int(), true);
								z2s_core->updateLocalMAX44009Params();
							} break;


							case LOCAL_CHANNEL_TYPE_I2C_BME280:
							case LOCAL_CHANNEL_TYPE_I2C_BMP280:
							case LOCAL_CHANNEL_TYPE_I2C_BME680:
							case LOCAL_CHANNEL_TYPE_I2C_SCD4X:
							case LOCAL_CHANNEL_TYPE_I2C_AHTX0:
							case LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280: {

								z2s_core->setLocalI2CGroupAddress(getParam2Int(), true);
								z2s_core->updateLocalI2CGroupParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_SHT4X: {

								z2s_core->setLocalSHT4xAddress(getParam2Int(), true);
								z2s_core->updateLocalSHT4xParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_ADC: {

								z2s_core->setLocalAdcAttenuation(getParam2Int(), true);
								z2s_core->updateLocalAdcParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_PWM: {

								z2s_core->setLocalPwmInvertLogic(getParam2Int() != 0, true);
							 z2s_core->updateLocalPwmParams();
							} break;


							case LOCAL_CHANNEL_TYPE_CALC_GPM: {

								int32_t fs_val = ESPUI.getControl(
									param_2_text)->getValueInt();

								if (fs_val < -1) fs_val = -1;
								if (fs_val > 100) fs_val = 100;

								z2s_core->setCalculatedGpmFailsafeDuty(
									static_cast<int8_t>(fs_val), true);
								ESPUI.updateNumber(
									param_2_text,
									z2s_core->getCalculatedGpmFailsafeDuty());

								auto *cgpm = static_cast<Supla::Sensor::CalculatedGPM *>(
									z2s_core->getZ2SElementPtr());
								if (cgpm)
									cgpm->onParamsUpdated(false);
							} break;
						} //LCHT_SW
					} break; //LCHT


					case SUPLA_CHANNELTYPE_THERMOMETER:
					case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR: {

						saveRemoteChannelData(channel_slot);
					} break;


					case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
					case SUPLA_CHANNELTYPE_DIMMERANDRGBLED: {

						// never the default branch - user_data_2 holds the scene id,
						// rgbcct_flags and music mode bytes of light channels
						auto *light = getZ2SLightElement(z2s_core);

						if (light && light->isTuyaLEDController()) {

							int32_t music_sensitivity = getParam2Int();

							if (music_sensitivity < 0) music_sensitivity = 0;
							if (music_sensitivity > 100) music_sensitivity = 100;

							z2s_core->setMusicSensitivity(music_sensitivity, true);
							ESPUI.updateNumber(
								param_2_text, z2s_core->getMusicSensitivity());
						}
					} break;


					default: {

						z2s_core->setChannelUserData2(getParam2Int());
					} break;
				}
			} break;//PARAM_2


			case GUI_CB_UPDATE_PARAM_3_FLAG: {

				switch (z2s_core->getZ2SChannelType()) {


					case SUPLA_CHANNELTYPE_LOCALCHANNEL: {

						switch (z2s_core->getZ2SLocalChannelType()) {


							case LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER:
							case LOCAL_CHANNEL_TYPE_CALC_THERMOMETER:
							case LOCAL_CHANNEL_TYPE_CALC_GPM:

								saveSourceChannelData(channel_slot);
								if (z2s_core->getZ2SLocalChannelType() ==
										LOCAL_CHANNEL_TYPE_CALC_THERMOMETER) {
									auto *ct = static_cast<Supla::Sensor::CalculatedThermometer *>(
										z2s_core->getZ2SElementPtr());
									if (ct) {
										ct->readSourceParameterValue();
									}
								} 
								else if (z2s_core->getZ2SLocalChannelType() ==
													LOCAL_CHANNEL_TYPE_CALC_GPM) {
									auto *cgpm = static_cast<Supla::Sensor::CalculatedGPM *>(
										z2s_core->getZ2SElementPtr());
									if (cgpm) {
										cgpm->onParamsUpdated(false);
									}
								}
							break;


#if Z2S_ENABLE_SUPLAN
							case LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE:

								z2s_core->setSupLanRemoteForwardSecondSource(
									ESPUI.getControl(param_3_number)->getValueInt() == 2, true);
								updateChannelInfoLabel(channel_slot, false);
							break;
#endif


							case LOCAL_CHANNEL_TYPE_GPIO_BINARY: {

								z2s_core->setLocalBinaryPullUp(
									ESPUI.getControl(param_3_number)->getValueInt(), true);

								z2s_core->updateLocalBinaryParams();
							} break;


							case LOCAL_CHANNEL_TYPE_GPIO_PWM: {

								z2s_core->setLocalPwmResolutionBits(
								  ESPUI.getControl(param_3_number)->getValueInt(), true);
								z2s_core->updateLocalPwmParams();
							} break;


							case LOCAL_CHANNEL_TYPE_I2C_BME280:
							case LOCAL_CHANNEL_TYPE_I2C_BMP280:
							case LOCAL_CHANNEL_TYPE_I2C_BME680:
							case LOCAL_CHANNEL_TYPE_I2C_SCD4X:
							case LOCAL_CHANNEL_TYPE_I2C_AHTX0:
							case LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280: {

								int32_t altitude = 
									ESPUI.getControl(param_3_number)->getValueInt();
								if (altitude < -500) altitude = -500;
								if (altitude > 9000) altitude = 9000;

								z2s_core->setLocalI2CGroupAltitude(altitude, true);
								ESPUI.updateNumber(param_3_number, altitude);
								z2s_core->updateLocalI2CGroupParams();
							} break;
						}
					}break;


					case SUPLA_CHANNELTYPE_RELAY: {

						auto *el = z2s_core->getZ2SElementPtr();
						if (z2s_core->getZ2SLocalChannelType() == 0 &&
						    el && el->getChannel() &&
						    el->getChannel()->isRollerShutterRelayType()) {

							int32_t delay_s = ESPUI.getControl(param_3_number)->getValueInt();
							if (delay_s < 0) delay_s = 0;
							if (delay_s > 65535) delay_s = 65535;

							z2s_core->setRollerShutterPostCmdPingDelayS(
							  static_cast<uint16_t>(delay_s), true);
							ESPUI.updateNumber(
							  param_3_number,
							  z2s_core->getRollerShutterPostCmdPingDelayS());
							updateChannelInfoLabel(channel_slot, false);
						}
					} break;


					case SUPLA_CHANNELTYPE_DIMMER:
					case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
					case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:

						saveLightCTRange(z2s_core, channel_slot, true);
					break;
				}
			} break;


			case GUI_CB_UPDATE_PARAM_4_FLAG: {

				switch (z2s_core->getZ2SChannelType()) {


					case SUPLA_CHANNELTYPE_LOCALCHANNEL: {

						switch (z2s_core->getZ2SLocalChannelType()) {


							case LOCAL_CHANNEL_TYPE_CALC_GPM:

								saveDestinationChannelData(channel_slot);
								updateChannelInfoLabel(channel_slot, false);
								break;
						}
					} break;


					case SUPLA_CHANNELTYPE_DIMMER:
					case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
					case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:

						saveLightCTRange(z2s_core, channel_slot, false);
					break;
				}
			} break;


			case GUI_CB_UPDATE_KEEPALIVE_FLAG: {

				z2s_core->setKeepAliveValue(
				  ESPUI.getControl(keepalive_number)->getValueInt());
			} break;


			case GUI_CB_UPDATE_TIMEOUT_FLAG: {

				z2s_core->setTimeoutValue(
				  ESPUI.getControl(timeout_number)->getValueInt());
			} break;


			case GUI_CB_UPDATE_REFRESH_FLAG: {

				int32_t refresh_value =
				  ESPUI.getControl(refresh_number)->getValueInt();

				// Tuya LED controller: send gap, raw ms (the light clamps it)
				if ((z2s_core->getZ2SLocalChannelType() == 0) &&
				    (z2s_core->getChannelModelId() ==
				     Z2S_DEVICE_DESC_TUYA_RGBWCT_LED_EF00))
					z2s_core->setRefreshMs((refresh_value > 0) ? refresh_value : 0);
				else
					z2s_core->setRefreshValue(refresh_value);
			} break;
		}
	}
}

/*****************************************************************************/

void editChannelFlagsCallback(BasicControl *sender, int type, void *param) {

	if (ESPUI.getControl(channel_selector)->getValueInt() >= 0) {

		uint8_t channel_slot = ESPUI.getControl(channel_selector)->getValueInt();

		auto z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_slot);

		switch ((uint32_t)param) {


			case GUI_CB_DISABLE_CHANNEL_NOTIFICATIONS_FLAG:
				{

					if (type == S_ACTIVE)
						z2s_core->setChannelUserDataFlags(
							USER_DATA_FLAG_DISABLE_NOTIFICATIONS);
					else
						z2s_core->clearChannelUserDataFlags(
						  USER_DATA_FLAG_DISABLE_NOTIFICATIONS);
				}
				break;


			case GUI_CB_TRV_AUTO_TO_SCHEDULE_FLAG:
				{

					if (type == S_ACTIVE)
						z2s_core->setChannelUserDataFlags(
						  USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE);
					else
						z2s_core->clearChannelUserDataFlags(
						  USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE);
				}
				break;


			case GUI_CB_TRV_AUTO_TO_SCHEDULE_MANUAL_FLAG:
				{

					if (type == S_ACTIVE)
						z2s_core->setChannelUserDataFlags(
						  USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE_MANUAL);
					else
						z2s_core->clearChannelUserDataFlags(
						  USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE_MANUAL);
				}
				break;


			case GUI_CB_TRV_FIXED_CALIBRATION_FLAG:
				{

					if (type == S_ACTIVE)
						z2s_core->setChannelUserDataFlags(
						  USER_DATA_FLAG_TRV_FIXED_CORRECTION);
					else {
						z2s_core->clearChannelUserDataFlags(
						  USER_DATA_FLAG_TRV_FIXED_CORRECTION);

						updateHvacFixedCalibrationTemperature(channel_slot, 0);
					}

					addGUICommand(gui_cmd_update_channel_info, -2);
				}
				break;


			case GUI_CB_TRV_COOPERATIVE_CHILDLOCK_FLAG: {

				if (type == S_ACTIVE)
					z2s_core->setChannelUserDataFlags(
						USER_DATA_FLAG_TRV_COOPERATIVE_CHILDLOCK);
				else
					z2s_core->clearChannelUserDataFlags(
						USER_DATA_FLAG_TRV_COOPERATIVE_CHILDLOCK);
			} break;


			case GUI_CB_ENABLE_RESEND_TEMPERATURE_FLAG: {

				if (type == S_ACTIVE) {

					z2s_core->setChannelUserDataFlags(
					  USER_DATA_FLAG_ENABLE_RESEND_TEMPERATURE);	
				}
				else {

					z2s_core->setRemoteIPAddress(0);
					z2s_core->setSuplaRemoteChannel(0xFF);

					z2s_core->clearChannelUserDataFlags(
						USER_DATA_FLAG_ENABLE_RESEND_TEMPERATURE | 
						USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS);
				}

				addGUICommand(gui_cmd_update_channel_info, -2);
			} break;


			case GUI_CB_SET_SORWNS_ON_START_FLAG:
				{

					if (type == S_ACTIVE)
						z2s_core->setChannelUserDataFlags(
						  USER_DATA_FLAG_SET_SORWNS_ON_START);
					else
						z2s_core->clearChannelUserDataFlags(
						  USER_DATA_FLAG_SET_SORWNS_ON_START);
				}
				break;


			case GUI_CB_SKIP_SUBDEVICE_REGISTRATION_FLAG:
				{

					if (type == S_ACTIVE)
						z2s_core->setChannelUserDataFlags(
						  USER_DATA_FLAG_SKIP_SUBDEVICE_REGISTRATION);
					else
						z2s_core->clearChannelUserDataFlags(
						  USER_DATA_FLAG_SKIP_SUBDEVICE_REGISTRATION);
				}
				break;

			
			case GUI_CB_RGBCCT_DIM_STOPS_AT_MIN_FLAG: {

				auto *light = getZ2SLightElement(z2s_core);

				if (light)
					light->setDimStoppingAtMin(type == S_ACTIVE);
			} break;


			case GUI_CB_RGBCCT_INVERT_CT_FLAG: {

				auto *light = getZ2SLightElement(z2s_core);

				if (light)
					light->setColorTemperatureInverted(type == S_ACTIVE);
			} break;


			case GUI_CB_EM_SW_REVERSE_ENERGY_FLAG: {

    		bool enabled = (type == S_ACTIVE);

    		if (enabled)
      		z2s_core->setChannelUserDataFlags(
        		USER_DATA_FLAG_EM_SW_REVERSE_ENERGY);
    		else
      		z2s_core->clearChannelUserDataFlags(
        		USER_DATA_FLAG_EM_SW_REVERSE_ENERGY);

    		if (z2s_core->getZ2SChannelType() ==
        	SUPLA_CHANNELTYPE_ELECTRICITY_METER) {
      	
					auto *em = static_cast<Supla::Sensor::Z2S_ElectricityMeter *>(
        		z2s_core->getZ2SElementPtr());
      		if (em)
        		em->onSwReverseEnergyFlagChanged(enabled);
    		}
				addGUICommand(gui_cmd_update_channel_info, -2);
			} break;
		}
	}
}

/*****************************************************************************/

void datatypeCallback(BasicControl *sender, int type, void *param) {

	int8_t device_attribute_type_selector_value =
	  ESPUI.getControl(
	         clusters_attributes_table[device_attribute_type_selector])
	    ->getValueInt();

	if (device_attribute_type_selector_value >= 0)
		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_size_number],
		  zigbee_datatypes[device_attribute_type_selector_value].zigbee_datatype_size);
}

/*****************************************************************************/

void TuyaDatapointIdSelectorCallback(BasicControl *sender, int type, void *param) {

	long Tuya_datapoint_id_selector_value =
	  ESPUI.getControl(
	         Tuya_devices_tab_controls_table[Tuya_datapoint_id_selector])
	    ->getValueInt();
	//log_i("Tuya_datapoint_id_selector_value")
	if (Tuya_datapoint_id_selector_value >= 0) {


		ESPUI.updateNumber(
		  Tuya_devices_tab_controls_table[Tuya_datapoint_id_number],
		  Tuya_datapoints[Tuya_datapoint_id_selector_value].Tuya_datapoint_id);

		ESPUI.updateSelect(
		  Tuya_devices_tab_controls_table[Tuya_datapoint_type_selector],
		  Tuya_datapoints[Tuya_datapoint_id_selector_value].Tuya_datapoint_type);

		//this is bit tricky as it assumes that type value = table index,
		//which should be OK, since we have fixed number of positions
		uint8_t datapoint_type_slot =
		  Tuya_datapoints[Tuya_datapoint_id_selector_value].Tuya_datapoint_type;

		ESPUI.updateNumber(
		  Tuya_devices_tab_controls_table[Tuya_datapoint_length_number],
		  Tuya_datapoint_types[datapoint_type_slot].Tuya_datapoint_type_length);

		ESPUI.updateLabel(
		  Tuya_devices_tab_controls_table[Tuya_datapoint_description_label], Tuya_datapoints[
				Tuya_datapoint_id_selector_value].Tuya_datapoint_description);
	} else
		ESPUI.updateSelect(
		  Tuya_devices_tab_controls_table[Tuya_datapoint_type_selector],
		  -1);
}

/*****************************************************************************/

void TuyaDatapointTypeSelectorCallback(
	BasicControl *sender, int type, void *param) {

	int8_t Tuya_datapoint_type_selector_value =
	  ESPUI.getControl(
	         Tuya_devices_tab_controls_table[Tuya_datapoint_type_selector])
	    ->getValueInt();

	if (Tuya_datapoint_type_selector_value >= 0)
		ESPUI.updateNumber(
		  Tuya_devices_tab_controls_table[Tuya_datapoint_length_number],
		  Tuya_datapoint_types[
				Tuya_datapoint_type_selector_value].Tuya_datapoint_type_length);
}

/*****************************************************************************/

void attributeCallback(BasicControl *sender, int type, void *param) {

	current_attribute_idx = type;

	if (sender)
		current_attribute_idx = ESPUI.getControl(
			clusters_attributes_table[device_attribute_id_selector])
		  ->getValueInt();

	if (current_attribute_idx >= 0) {

		uint32_t zigbee_datatypes_count = sizeof(zigbee_datatypes) / 
			sizeof(zigbee_datatype_t);

		for (uint8_t datatypes_counter = 0; datatypes_counter < 
				 zigbee_datatypes_count; datatypes_counter++) {

			if (zigbee_datatypes[datatypes_counter].zigbee_datatype_id == 
					zigbee_attributes[current_attribute_idx].zigbee_attribute_datatype_id) {

				ESPUI.updateSelect(
				  clusters_attributes_table[device_attribute_type_selector],
				  datatypes_counter);
				ESPUI.updateNumber(
				  clusters_attributes_table[device_attribute_size_number],
				  zigbee_datatypes[datatypes_counter].zigbee_datatype_size);
				break;
			}
		}
		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_id_text],
		  zigbee_attributes[current_attribute_idx].zigbee_attribute_id);

		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_value_selector], -1);

		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_value_text], 0);
	} else {

		ESPUI.updateSelect(
		  clusters_attributes_table[device_attribute_type_selector], -1);
		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_size_number], 0);
		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_id_text], 0);
		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_value_selector], -1);

		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_value_text], 0);
	}
	sortAttributeValuesSelectors();
}

/*****************************************************************************/

void clusterCallback(BasicControl *sender, int type, void *param) {

	int32_t val = sender ? sender->getValueInt() : type;
	
	if (val == current_cluster_id) {
		return;
	}
	if (val >= -1) {
		addGUICommand(gui_cmd_cluster_callback);
	}
}

/*****************************************************************************/

void valueCallback(BasicControl *sender, int type, void *param) {

	int16_t sender_value = sender->getValueInt();  //zigbee_attribute_values has > 128 entries

	if (sender_value >= 0) {

		int8_t attribute_type_idx = ESPUI.getControl(
		                                   clusters_attributes_table[device_attribute_type_selector])
		                              ->getValueInt();

		uint8_t attribute_type = attribute_type_idx >= 0 ? zigbee_datatypes[attribute_type_idx].zigbee_datatype_id : 0xFF;

		if (attribute_type == ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING) {

			ESPUI.updateNumber(
			  clusters_attributes_table[device_attribute_size_number],
			  strlen(
			    zigbee_attribute_values[sender_value].zigbee_attribute_value_str)
			    / 2);
			ESPUI.updateText(
			  clusters_attributes_table[device_attribute_value_text],
			  zigbee_attribute_values[sender_value].zigbee_attribute_value_str);
		} else
			ESPUI.updateNumber(
			  clusters_attributes_table[device_attribute_value_text],
			  zigbee_attribute_values[sender_value].zigbee_attribute_value);
	} else
		ESPUI.updateNumber(
		  clusters_attributes_table[device_attribute_value_text], 0);
}

/*****************************************************************************/

void advancedDeviceSelectorCallback(
  BasicControl *sender, int type, void *param) {

  char general_purpose_gui_buffer[512] = {};

  int sender_value = type;

  if (sender)
    sender_value = sender->getValueInt();

  Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(sender_value);

  if (!device) {

    updateLabel_C(advanced_device_info_label, three_dots_str);

    if (isSonoffValvePresent)
      enableSonoffValveGUI(false);
    if (isSonoffDualValvePresent)
      enableSonoffDualValveGUI(false);
    if (isTuyaGasDetectorPresent)
      enableTuyaGasDetectorGUI(false);
    if (isMoesAlarmPresent)
      enableMoesAlarmGUI(false);
    return;
  }

  log_i("sender_value %d", sender_value);

  uint32_t desc_id = device->getDeviceDescId();

  if (desc_id == Z2S_DEVICE_DESC_SONOFF_SMART_VALVE)
    enableSonoffValveGUI(true);
  else {
    if (isSonoffValvePresent)
      enableSonoffValveGUI(false);
  }

  if (desc_id == Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE)
    enableSonoffDualValveGUI(true);
  else {
    if (isSonoffDualValvePresent)
      enableSonoffDualValveGUI(false);
  }

  if (desc_id == Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR)
    enableTuyaGasDetectorGUI(true);
  else {
    if (isTuyaGasDetectorPresent)
      enableTuyaGasDetectorGUI(false);
  }

  if (desc_id == Z2S_DEVICE_DESC_MOES_ALARM)
    enableMoesAlarmGUI(true);
  else {
    if (isMoesAlarmPresent)
      enableMoesAlarmGUI(false);
  }

  sprintf_P(
    general_purpose_gui_buffer, "<b><i>Manufacturer name</i></b> %s <b>| <i>"
  	"model ID</b></i> %s", device->getManufacturerName(),
		device->getModelName());

  updateLabel_P(advanced_device_info_label, general_purpose_gui_buffer);
}
/*****************************************************************************/

// 32 hex digits, '-', ':' and spaces ignored (as telnet parseHex16)
static bool GUI_parseHex16(const char *s, uint8_t out[16]) {
	if (!s) return false;
	int n = 0;
	for (; *s; s++) {
		char c = *s;
		if ((c == '-') || (c == ':') || (c == ' ')) continue;
		int v;
		if ((c >= '0') && (c <= '9')) v = c - '0';
		else if ((c >= 'a') && (c <= 'f')) v = c - 'a' + 10;
		else if ((c >= 'A') && (c <= 'F')) v = c - 'A' + 10;
		else return false;
		if (n >= 32) return false;
		if (n & 1) out[n / 2] |= v; else out[n / 2] = v << 4;
		n++;
	}
	return n == 32;
}

void gatewayCallback(BasicControl *sender, int type, void *param) {

	switch ((uint32_t)param) {


		case GUI_CB_ENABLE_GUI_FLAG: {

			if (Supla::Storage::ConfigInstance()->setInt8(
						Z2S_ENABLE_GUI_ON_START_V2,
						ESPUI.getControl(enable_gui_switcher)->getValueInt()))
				Supla::Storage::ConfigInstance()->commit();
			} break;


		case GUI_CB_FORCE_CONFIG_FLAG: {

			if (Supla::Storage::ConfigInstance()->setUInt8(
					Z2S_FORCE_CONFIG_ON_START,
			  	ESPUI.getControl(force_config_switcher)->getValueInt()))
				Supla::Storage::ConfigInstance()->commit();
		} break;


		case GUI_CB_GUI_DELAY_FLAG: {

			if (Supla::Storage::ConfigInstance()->setInt32(
					Z2S_GUI_ON_START_DELAY_V2,
					ESPUI.getControl(gui_start_delay_number)->getValueInt()))
				Supla::Storage::ConfigInstance()->commit();
			} break;


		case GUI_CB_ACR_TIMEOUT_FLAG: {

			int32_t auto_connection_reset_timeout = ESPUI.getControl(
				auto_connection_reset_timeout_number)->getValueInt();

			if (Supla::Storage::ConfigInstance()->setInt32(
				  	Z2S_AUTO_CONNECTION_RESET_TIMEOUT,
				  	auto_connection_reset_timeout)) {

				Supla::Storage::ConfigInstance()->commit();

				_auto_connection_reset_timeout = auto_connection_reset_timeout;
				SuplaDevice.setAutomaticResetOnConnectionProblem(
					_auto_connection_reset_timeout);
			}
		} break;


		case GUI_CB_SAVE_MDNS_NAME_FLAG: {

			char mdns_name[sizeof(GatewayMDNSLocalName)];
			auto mdns_result = Z2S_normalizeMDNSName(
				ESPUI.getControl(gateway_mdns_name_text)->getValueCstr(),
				mdns_name, sizeof(mdns_name));

			char mdns_info[sizeof(gateway_mdns_name_hint) + 96];

			if (mdns_result == Z2S_MDNS_NAME_INVALID) {

				snprintf(mdns_info, sizeof(mdns_info),
				         "%s<br>NOT SAVED: empty name or forbidden character "
				         "(space, dot, slash, quotes, brackets, : ? # @ %%)",
				         gateway_mdns_name_hint);
				ESPUI.updateLabel(gateway_mdns_name_info_label, mdns_info);
				break;
			}

			if (!Supla::Storage::ConfigInstance()->setString(
						Z2S_GATEWAY_MDNS_LOCAL_NAME, mdns_name) ||
			    !Supla::Storage::ConfigInstance()->commit()) {

				snprintf(mdns_info, sizeof(mdns_info),
				         "%s<br>NOT SAVED: config write failed",
				         gateway_mdns_name_hint);
				ESPUI.updateLabel(gateway_mdns_name_info_label, mdns_info);
				break;
			}

			snprintf(GatewayMDNSLocalName, sizeof(GatewayMDNSLocalName), "%s",
			         mdns_name);

			// Applies at once when mDNS runs; otherwise MDNS.begin() picks the
			// new name up when network services start.
			esp_err_t mdns_err = mdns_hostname_set(GatewayMDNSLocalName);
			log_i("mDNS name saved: %s (live update: %s)", GatewayMDNSLocalName,
			      (mdns_err == ESP_OK) ? "OK" : esp_err_to_name(mdns_err));

			Z2S_applyGuiHostNames();
			ESPUI.updateText(gateway_mdns_name_text, GatewayMDNSLocalName);

			snprintf(mdns_info, sizeof(mdns_info), "%s<br>Saved: %s.local%s",
			         gateway_mdns_name_hint, GatewayMDNSLocalName,
			         (mdns_result == Z2S_MDNS_NAME_SHORTENED) ?
			           " (shortened to 11 bytes)" : "");
			ESPUI.updateLabel(gateway_mdns_name_info_label, mdns_info);
		} break;


		case GUI_CB_SAVE_EXTRA_HOST_FLAG: {

			char extra_host[Z2S_HOST_NAME_MAX + 1];
			Z2S_normalizeHostName(
				ESPUI.getControl(gateway_extra_host_text)->getValueCstr(),
				extra_host, sizeof(extra_host));

			if (Supla::Storage::ConfigInstance()->setString(
						Z2S_GATEWAY_EXTRA_HOST, extra_host))
				Supla::Storage::ConfigInstance()->commit();

			// Takes effect at once, no restart needed.
			snprintf(s_gui_extra_host, sizeof(s_gui_extra_host), "%s", extra_host);
			s_gui_extra_host_loaded = true;
			Z2S_applyGuiHostNames();
			ESPUI.updateText(gateway_extra_host_text, extra_host);
		} break;


		case GUI_CB_USE_NEW_AT_FLAG: {

			uint8_t use_new_at_model =ESPUI.getControl(
				use_new_at_model_switcher)->getValueInt();

			if (Supla::Storage::ConfigInstance()->setUInt8(
						Z2S_USE_NEW_AT_MODEL, use_new_at_model))
				Supla::Storage::ConfigInstance()->commit();

				_use_new_at_model = use_new_at_model;
		} break;


#if Z2S_DIAG_ENABLED
		case GUI_CB_DIAG_START_FLAG:
		case GUI_CB_DIAG_RESTART_FLAG: {

			if (type != B_UP) break;

			const char *error = Z2S_diagStart(
			  ESPUI.getControl(diag_hours_selector)->getValueInt());
			GUI_updateDiagStatus(error);
			if (!error && ((uint32_t)param == GUI_CB_DIAG_RESTART_FLAG))
				SuplaDevice.scheduleSoftRestart(1000);
		} break;


		case GUI_CB_DIAG_STOP_FLAG: {

			if (type != B_UP) break;

			Z2S_diagStop();
			GUI_updateDiagStatus();
		} break;


		case GUI_CB_DIAG_DELETE_FLAG: {

			if (type != B_UP) break;

			GUI_updateDiagStatus(Z2S_diagDelete());
		} break;
#endif


		case GUI_CB_CLEAR_RESTARTS_FLAG: {

			if (type != B_UP) break;

			if (!Z2S_restartInfoClear())
				log_e("Restart counters not cleared: flash write failed");

			Z2S_LOCAL_BUF(char, restarts_mem_buf, GATEWAY_STATUS_SIZE,
			              GATEWAY_STATUS_SIZE);
			fillMemoryUptimeInformation(restarts_mem_buf, GATEWAY_STATUS_SIZE);
			updateLabel_P(gateway_memory_info, restarts_mem_buf);
		} break;


		case GUI_CB_RESTORE_IDENTITY_FLAG: {

			if (type != B_UP) break;

			uint8_t guid[16], authkey[16];
			const char *msg = nullptr;
			auto *cfg = Z2S_LittleFsConfig::instance();

			if (strcmp(ESPUI.getControl(identity_confirm_text)->getValueCstr(),
			           "RESTORE") != 0)
				msg = "Type RESTORE (capital letters) to confirm.";
			else if (!GUI_parseHex16(
			           ESPUI.getControl(identity_guid_text)->getValueCstr(), guid) ||
			         !GUI_parseHex16(
			           ESPUI.getControl(identity_authkey_text)->getValueCstr(),
			           authkey))
				msg = "GUID and AuthKey must be 32 hex digits each.";
			else if (!cfg || !cfg->restoreIdentity(guid, authkey))
				msg = "<span style='color:#f87171'><b>Restoring the identity FAILED"
				      "</b></span> - see log / telnet CONFIG-INFO.";
			else {
				msg = "<b>Identity saved - restarting...</b>";
				log_i("GUI: Supla identity restored, restarting");
				SuplaDevice.scheduleSoftRestart(2000);
			}
			memset(authkey, 0, sizeof(authkey));
			// never keep the AuthKey in the page
			ESPUI.updateText(identity_authkey_text, empty_str);
			ESPUI.updateText(identity_confirm_text, empty_str);
			ESPUI.updateLabel(identity_result_label, msg);
		} break;


		case GUI_CB_SAVE_PASSWORD_FLAG:
		case GUI_CB_REMOVE_PASSWORD_FLAG: {

			if (type != B_UP) break;

			BasicControl *first  = ESPUI.getControl(password_text);
			BasicControl *second = ESPUI.getControl(password_repeat_text);
			const char *error = nullptr;

			if ((uint32_t)param == GUI_CB_REMOVE_PASSWORD_FLAG) {
				if (!Z2S_authHasPassword())
					error = "There is no password to remove.";
				else if (!Z2S_authSetPassword(nullptr))
					error = "<b>NOT REMOVED:</b> flash write failed.";
			} else if (strcmp(first->getValueCstr(), second->getValueCstr()) != 0)
				error = "<b>NOT SAVED:</b> the two passwords are different.";
			else if (!Z2S_Auth::validPassword(first->getValueCstr()))
				error = "<b>NOT SAVED:</b> the password needs 6-32 characters "
				        "(letters like &#261; count as 2).";
			else if (!Z2S_authSetPassword(first->getValueCstr()))
				error = "<b>NOT SAVED:</b> flash write failed.";

			// Never keep it: not in the fields and not in their buffers. An
			// empty value is sent even if this copy is empty already.
			for (BasicControl *c : {first, second}) {
				if (c->str_buf) {
					memset(c->str_buf, ' ', c->str_cap);
					c->str_buf[c->str_cap] = '\0';
				}
				ESPUI.updateText(c->id, empty_str);
			}

			ESPUI.updateLabel(
			  password_info_label, error ? error : gatewayPasswordHint());

			if (!error) {
#ifdef USE_TELNET_CONSOLE
				Z2S_telnetEndSession();
#endif
				// The pages reload and get the login page
				ESPUI.reloadWindows();
			}
		} break;


		case GUI_CB_TELNET_FLAG: {

			if ((type != S_ACTIVE) && (type != S_INACTIVE)) break;

			// loop() starts or stops the server
			if (!Z2S_setTelnetEnabled(type == S_ACTIVE)) {
				log_e("Telnet switch: NVS write failed");
				ESPUI.updateSwitcher(telnet_switcher, Z2S_telnetEnabled());
			}
		} break;


		case GUI_CB_GUI_RESTART_FLAG: {

			if (type == B_UP) 
				SuplaDevice.scheduleSoftRestart(500);			
		} break;


		case GUI_CB_ZIGBEE_NCP_MODE_FLAG: {

			int8_t ncp_mode = ESPUI.getControl(
				zigbee_ncp_disabled_switcher)->getValueInt() ?
				  Z2S_ZIGBEE_NCP_MODE_NONE : Z2S_ZIGBEE_NCP_MODE_C6;

			if (Supla::Storage::ConfigInstance()->setInt8(
						Z2S_ZIGBEE_NCP_MODE, ncp_mode))
				Supla::Storage::ConfigInstance()->commit();
		} break;


#if defined(USE_GEMINI_PROTOCOL_HOST)
		case GUI_CB_SAVE_NCP_PINS_FLAG: {

			if (type != B_UP) break;

			int32_t ncp_tx = ESPUI.getControl(ncp_pin_tx_number)->getValueInt();
			int32_t ncp_rx = ESPUI.getControl(ncp_pin_rx_number)->getValueInt();

			char msg[160];
			char ncp_info[352];

			if (!Z2S_isNcpLinkPinsUsable(ncp_tx, ncp_rx)) {

				snprintf(
				  msg, sizeof(msg),
				  "GPIO%ld / GPIO%ld can't be used (same pin, flash/PSRAM, console, "
				  "button, status LED or a pin taken by a driver) - not saved",
				  (long)ncp_tx, (long)ncp_rx);
			}
			else {

				auto cfg = Supla::Storage::ConfigInstance();

				if (cfg && cfg->setInt32(Z2S_NCP_PIN_TX, ncp_tx) &&
				    cfg->setInt32(Z2S_NCP_PIN_RX, ncp_rx)) {

					cfg->commit();
					snprintf(msg, sizeof(msg), "Saved - restart the gateway to apply");
				}
				else
					snprintf(msg, sizeof(msg), "Saving failed");
			}

			fillNcpPinsInfo(ncp_info, sizeof(ncp_info), msg);
			updateLabel_C(ncp_pins_info_label, ncp_info);
		} break;
#endif


#if defined(USE_GEMINI_PROTOCOL_HOST) || !CONFIG_IDF_TARGET_ESP32S3
		case GUI_CB_SAVE_C6_BOARD_FLAG: {

			if (type != B_UP) break;

			int32_t mode = ESPUI.getControl(c6_antenna_selector)->getValueInt();

#if defined(USE_GEMINI_PROTOCOL_HOST)
			int32_t led_type = ESPUI.getControl(c6_led_type_selector)->getValueInt();
			int32_t led_pin  = ESPUI.getControl(c6_led_pin_number)->getValueInt();
			int32_t led_trf  =
			  ESPUI.getControl(c6_led_traffic_switcher)->getValueInt() ? 1 : 0;
#endif

			char msg[160];
			char board_info[480];

			auto cfg = Supla::Storage::ConfigInstance();

			if ((mode < GEMINI_C6_ANT_EXTERNAL) || (mode > GEMINI_C6_ANT_NONE)) {

				snprintf(msg, sizeof(msg), "Select the antenna - not saved");
			}
#if defined(USE_GEMINI_PROTOCOL_HOST)
			else if ((led_type < GEMINI_C6_LED_RGB) || (led_type > GEMINI_C6_LED_NONE)) {

				snprintf(msg, sizeof(msg), "Select the C6 LED type - not saved");
			}
			else if ((led_type != GEMINI_C6_LED_NONE) && !c6LedPinOk(led_pin, mode)) {

				snprintf(
				  msg, sizeof(msg),
				  "C6 GPIO%ld can't be used for the LED (link, USB, BOOT, antenna "
				  "switch or not a C6 GPIO) - not saved", (long)led_pin);
			}
			else if (!cfg || !cfg->setInt8(Z2S_C6_ANTENNA, (int8_t)mode) ||
			         !cfg->setInt8(Z2S_C6_LED_TYPE, (int8_t)led_type) ||
			         !cfg->setInt32(Z2S_C6_LED_PIN, led_pin) ||
			         !cfg->setInt8(Z2S_C6_LED_TRAFFIC, (int8_t)led_trf)) {
#else
			else if (!cfg || !cfg->setInt8(Z2S_C6_ANTENNA, (int8_t)mode)) {
#endif

				snprintf(msg, sizeof(msg), "Saving failed");
			}
			else {

				cfg->commit();
				_c6_antenna = (int8_t)mode;

#if defined(USE_GEMINI_PROTOCOL_HOST)
				_c6_led_type    = (int8_t)led_type;
				_c6_led_pin     = (led_type == GEMINI_C6_LED_NONE) ? -1 : led_pin;
				_c6_led_traffic = (int8_t)led_trf;

				G_PktNcpBoardCfg board = {
				  (uint8_t)mode, (uint8_t)_c6_led_type, (int8_t)_c6_led_pin,
				  (uint8_t)(led_trf ? GEMINI_C6_LED_FLAG_TRAFFIC : 0) };

				switch (GeminiBridge::hostSetC6Board(board)) {

					case GEMINI_BOARD_APPLIED:
						snprintf(msg, sizeof(msg), "Saved and applied on the C6"); break;
					case GEMINI_BOARD_LED_REFUSED:
						snprintf(msg, sizeof(msg), "Saved - the C6 refused GPIO%ld for its "
						         "LED (in use or reserved), the LED is off",
						         (long)led_pin); break;
					case GEMINI_BOARD_NO_REPLY:
						snprintf(msg, sizeof(msg), "Saved - the C6 didn't confirm, "
						         "it gets it again at the next link-up"); break;
					default:
						snprintf(msg, sizeof(msg), "Saved"); break;
				}
#else
				geminiApplyC6Antenna((uint8_t)mode);
				snprintf(msg, sizeof(msg), "Saved and applied");
#endif
			}

			fillC6BoardInfo(board_info, sizeof(board_info), msg);
			updateLabel_C(c6_board_info_label, board_info);
		} break;
#endif


		case GUI_CB_SAVE_STATUS_LED_FLAG: {

			if (type != B_UP) break;

			int32_t led_type = ESPUI.getControl(
				status_led_type_selector)->getValueInt();
			int32_t led_pin = ESPUI.getControl(
				status_led_pin_number)->getValueInt();

			char msg[144];
			char led_info[224];

			if ((led_type < Z2S_STATUS_LED_TYPE_RGB) ||
			    (led_type > Z2S_STATUS_LED_TYPE_NONE)) {

				snprintf(msg, sizeof(msg), "Select the LED type - not saved");
			}
			else if ((led_type != Z2S_STATUS_LED_TYPE_NONE) &&
			         !Z2S_isStatusLedPinUsable(led_pin)) {

				snprintf(
				  msg, sizeof(msg),
				  "GPIO%ld can't be used (flash/PSRAM, console, button, NCP, C6 "
				  "antenna switch or a pin taken by a driver) - not saved",
				  (long)led_pin);
			}
			else {

				if (led_type == Z2S_STATUS_LED_TYPE_NONE)
					led_pin = -1;

				auto cfg = Supla::Storage::ConfigInstance();

				if (cfg && cfg->setInt8(Z2S_STATUS_LED_TYPE, (int8_t)led_type) &&
				    cfg->setInt32(Z2S_STATUS_LED_PIN, led_pin)) {

					cfg->commit();
					snprintf(msg, sizeof(msg), "Saved - restart the gateway to apply");
				}
				else
					snprintf(msg, sizeof(msg), "Saving failed");
			}

			fillStatusLedInfo(led_info, sizeof(led_info), msg);
			updateLabel_C(status_led_info_label, led_info);
		} break;


		case GUI_CB_SAVE_SOLAR_LOCATION_FLAG: {

			if (type != B_UP) break;

			const char *raw = ESPUI.getControl(
			  gateway_solar_location_text)->getValueCstr();
			bool cleared = false;

			if (Z2S_Solar::parseCsv(raw, &cleared)) {
				char norm[40] = {};
				if (!cleared) {
					Z2S_Solar::formatCsv(norm, sizeof(norm));
				}
				auto cfg = Supla::Storage::ConfigInstance();
				if (cfg) {
					if (cleared) {
						cfg->eraseKey(Z2S_SOLAR_LOCATION);
					} else {
						cfg->setString(Z2S_SOLAR_LOCATION, norm);
					}
					cfg->commit();
				}
				ESPUI.updateText(gateway_solar_location_text, norm);

				Z2S_LOCAL_BUF(char, solar_mem_buf, GATEWAY_STATUS_SIZE,
				              GATEWAY_STATUS_SIZE);
				fillMemoryUptimeInformation(solar_mem_buf, GATEWAY_STATUS_SIZE);
				updateLabel_P(gateway_memory_info, solar_mem_buf);
			}
			else {
				log_w("Invalid solar location CSV: '%s'", raw ? raw : "");
				char prev[40] = {};
				Z2S_Solar::formatCsv(prev, sizeof(prev));
				ESPUI.updateText(gateway_solar_location_text, prev);
			}
		} break;
	}
}

/*****************************************************************************/

void TuyaCustomCmdCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(gui_cmd_Tuya_custom_cmd_callback, (int32_t)param);
}

/*****************************************************************************/

void TuyaCustomCmdMain(int32_t custom_flag) {

	char general_purpose_gui_buffer[512] = {};

	if (ESPUI.getControl(Tuya_devices_tab_controls_table[
		Tuya_device_selector])->getValueInt() >= 0) {

		uint8_t Tuya_device_selector_value = ESPUI.getControl(
			Tuya_devices_tab_controls_table[
				Tuya_device_selector])->getValueInt();

		zbg_device_params_t device;
		log_i(
		  "device_selector value %u, param id %d", Tuya_device_selector_value,
		  custom_flag);

		device.endpoint = 1;
		device.cluster_id = TUYA_PRIVATE_CLUSTER_EF00;

		uint8_t cmd_id;

		uint16_t tsn_id = random(0x0000, 0xFFFF);

		Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(
			Tuya_device_selector_value);

    if (z2s_device) {

      memcpy(
        &device.ieee_addr,
        z2s_device->getDeviceIeeeAddress(),
        sizeof(esp_zb_ieee_addr_t));

      device.short_addr = z2s_device->getDeviceShortAddress();
    }
		else 
			return;

		switch (custom_flag) {

			case GUI_CB_SEND_TUYA_REQUEST_FLAG:
				{

					uint8_t cmd_dp_id = ESPUI.getControl(
						Tuya_devices_tab_controls_table[
							Tuya_datapoint_id_number])->getValueInt();

					if (cmd_dp_id == 0) {

						updateLabel_C(
						  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
						  "Tuya datapoint id must be in range [1...255]!");
						return;
					}

					int8_t cmd_dp_type = ESPUI.getControl(
					  Tuya_devices_tab_controls_table[
							Tuya_datapoint_type_selector])->getValueInt();

					if (cmd_dp_type < 0) {

						updateLabel_C(
						  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
						  "Tuya datapoint type not selected!");
						return;
					}

					uint8_t cmd_dp_length = ESPUI.getControl(
						Tuya_devices_tab_controls_table[
							Tuya_datapoint_length_number])->getValueInt();

					if ((cmd_dp_length == 0 || cmd_dp_length > 58)) {

						updateLabel_C(
						  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
						  "Tuya datapoint length must be in range [1..58]!");
						return;
					}

					int32_t cmd_dp_value = ESPUI.getControl(
					  Tuya_devices_tab_controls_table[
							Tuya_datapoint_value_number])->getValueInt();

					Tuya_custom_cmd_dp = cmd_dp_id;

					current_Tuya_payload_label =
					  Tuya_devices_tab_controls_table[Tuya_device_payload_label];

					uint8_t Tuya_data_cmd = TUYA_REQUEST_CMD;

					if (z2s_device->checkDeviceUserDataFlags(
								ZBD_USER_DATA_FLAG_TUYA_USE_SEND_DATA))
						Tuya_data_cmd = TUYA_SEND_CMD;

					bool result = sendTuyaRequestCmdData(
					  &zbGateway, &device, cmd_dp_id, cmd_dp_type, cmd_dp_value, true,
					  Tuya_data_cmd);

					if (result) {

						if (*zbGateway.getCustomCmdStatusLastResult() == 
								ESP_ZB_ZCL_STATUS_SUCCESS) {

							sprintf_P(
							  general_purpose_gui_buffer, "Tuya custom cluster data request "
								"sent successfully! <br>Datapoint id   = %u(0x%02X)<br>"
							  "Datapoint type = %s(0x%02X)<br>Datapoint length 	= %u(0x%02X)"
							  "<br>Datapoint value = %u(0x%02X)",
							  cmd_dp_id, cmd_dp_id,
							  Tuya_datapoint_types[cmd_dp_type].Tuya_datapoint_type_name,
							  Tuya_datapoint_types[cmd_dp_type].Tuya_datapoint_type_id,
							  cmd_dp_length, cmd_dp_length, cmd_dp_value, cmd_dp_value);

							updateLabel_P(
							  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
							  general_purpose_gui_buffer);
						} else {

							sprintf_P(
							  general_purpose_gui_buffer, "Tuya custom cluster data request "
							                              "failed! <br>Status         = %u(0x%02X)<br>Datapoint id   = "
							                              "%u(0x%02X)<br>Datapoint type = %s(0x%02X)<br>Datapoint length"
							                              " 	= %u(0x%02X)<br>Datapoint value = %u(0x%02X)",
							  *zbGateway.getCustomCmdStatusLastResult(),
							  *zbGateway.getCustomCmdStatusLastResult(),
							  cmd_dp_id, cmd_dp_id,
							  Tuya_datapoint_types[cmd_dp_type].Tuya_datapoint_type_name,
							  Tuya_datapoint_types[cmd_dp_type].Tuya_datapoint_type_id,
							  cmd_dp_length, cmd_dp_length, cmd_dp_value, cmd_dp_value);

							updateLabel_P(
							  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
							  general_purpose_gui_buffer);
							updateLabel_C(
							  Tuya_devices_tab_controls_table[Tuya_device_payload_label],
							  three_dots_str);
						}
					} else {

						updateLabel_C(
						  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
						  device_query_failed_str);
						updateLabel_C(
						  Tuya_devices_tab_controls_table[Tuya_device_payload_label],
						  three_dots_str);
					}
				}
				break;

			case GUI_CB_SEND_TUYA_QUERY_FLAG:
				{

					updateLabel_C(
					  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
					  three_dots_str);
					updateLabel_C(
					  Tuya_devices_tab_controls_table[Tuya_device_payload_label],
					  three_dots_str);

					uint8_t cmd_dp_id = ESPUI.getControl(
					                           Tuya_devices_tab_controls_table[Tuya_datapoint_id_number])
					                      ->getValueInt();

					Tuya_custom_cmd_dp = cmd_dp_id;

					current_Tuya_payload_label =
					  Tuya_devices_tab_controls_table[Tuya_device_payload_label];

					bool result = sendTuyaQueryCmd(&zbGateway, &device, true);

					if (result) {

						if (*zbGateway.getCustomCmdStatusLastResult() == ESP_ZB_ZCL_STATUS_SUCCESS) {

							sprintf_P(
							  general_purpose_gui_buffer,
							  "Tuya custom cluster data query sent successfully!");

							updateLabel_P(
							  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
							  general_purpose_gui_buffer);
						} else {

							sprintf_P(
							  general_purpose_gui_buffer, "Tuya custom cluster data query "
							                              "failed! <br>Status = %u(0x%02X)",
							  *zbGateway.getCustomCmdStatusLastResult(),
							  *zbGateway.getCustomCmdStatusLastResult());

							updateLabel_P(
							  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
							  general_purpose_gui_buffer);
						}
					} else {

						updateLabel_C(
						  Tuya_devices_tab_controls_table[Tuya_device_cmd_result_label],
						  device_query_failed_str);

						updateLabel_C(
						  Tuya_devices_tab_controls_table[Tuya_device_payload_label],
						  three_dots_str);
					}
				}
				break;
		}
	}
}

/*****************************************************************************/

void updateActionSummary(z2s_channel_action_t &new_action) {

	current_action_id = Z2S_findNextActionPosition(0);

	if (current_action_id >= 0) {

		current_action_counter = Z2S_getActionCounter(current_action_id);
		Z2S_loadAction(current_action_id, new_action);
		//sprintfAction(new_action);
		//ESPUI.updateLabel(actions_table_label, working_str);
		addGUICommand(
			gui_cmd_build_actions_table, current_action_counter - 1);
	} 
	else {

		current_action_counter = -1;
		//working_str = "Actions table is empty.";
		//ESPUI.updateLabel(actions_table_label, working_str);
		addGUICommand(gui_cmd_build_actions_table, 0);
	}
}

/*****************************************************************************/

void actionsTableCallback(BasicControl *sender, int type, void *param) {
  
	if (type == B_UP) {
    
		addGUICommand(gui_cmd_action_callback, (int32_t)param);
  }
}

/*****************************************************************************/

void actionsTableCallbackCmd(uint32_t gui_cb_action_flag) {

	if (true) {

		z2s_channel_action_t new_action = {};

		working_str = "No actions";

		switch (gui_cb_action_flag) {


			case GUI_CB_ACTION_FIRST_FLAG:
				{

					int16_t first_action = Z2S_findNextActionPosition(0);
					if (first_action >= 0) {

						current_action_id = first_action;
						current_action_counter = Z2S_getActionCounter(first_action);

						Z2S_loadAction(first_action, new_action);
						//sprintfAction(new_action);
						//ESPUI.updateLabel(actions_table_label, working_str);
						updateActionDetails(new_action);
						sendActionsTableHighlight(
							actions_table_label_2, current_action_counter - 1);
					}
				}
				break;


			case GUI_CB_ACTION_NEXT_FLAG:
				{

					if (current_action_id < 0)
						return;

					int16_t next_action = Z2S_findNextActionPosition(current_action_id + 1);
					if (next_action >= 0) {

						current_action_id = next_action;
						current_action_counter = Z2S_getActionCounter(next_action);

						Z2S_loadAction(next_action, new_action);
						//sprintfAction(new_action);
						//ESPUI.updateLabel(actions_table_label, working_str);
						sendActionsTableHighlight(
							actions_table_label_2, current_action_counter - 1);
						updateActionDetails(new_action);
					}
				}
				break;


			case GUI_CB_ACTION_PREV_FLAG:
				{

					if (current_action_id <= 0)
						return;

					int16_t prev_action = Z2S_findPrevActionPosition(current_action_id - 1);
					if (prev_action >= 0) {

						current_action_id = prev_action;
						current_action_counter = Z2S_getActionCounter(prev_action);

						Z2S_loadAction(prev_action, new_action);
						//sprintfAction(new_action);
						//ESPUI.updateLabel(actions_table_label, working_str);
						sendActionsTableHighlight(
							actions_table_label_2, current_action_counter - 1);
						updateActionDetails(new_action);
					}
				}
				break;


			case GUI_CB_ACTION_LAST_FLAG:
				{

					if (current_action_id < 0)
						return;

					int16_t last_action = Z2S_findPrevActionPosition(Z2S_ACTIONS_MAX_NUMBER);
					if (last_action >= 0) {

						current_action_id = last_action;
						current_action_counter = Z2S_getActionCounter(last_action);

						Z2S_loadAction(last_action, new_action);
						//sprintfAction(new_action);
						//ESPUI.updateLabel(actions_table_label, working_str);
						sendActionsTableHighlight(
							actions_table_label_2, current_action_counter - 1);
						updateActionDetails(new_action);
					}
				}
				break;


			case GUI_CB_ACTION_EDIT_FLAG:
				{

					if ((current_action_gui_state != VIEW_ACTION) || (current_action_id == -1))
						return;

					previous_action_gui_state = current_action_gui_state;
					current_action_gui_state = EDIT_ACTION;
					Z2S_loadAction(current_action_id, new_action);
					enableActionDetails(true);
					updateActionDetails(new_action);
					updateActionButtons();
					enableActionsTable(false);
				}
				break;


			case GUI_CB_ACTION_COPY_FLAG:
				{

					if ((current_action_gui_state != VIEW_ACTION) || 
							(current_action_id == -1))
						return;

					new_action_id = Z2S_findFreeActionIndex();

					if (new_action_id == -1) {

						ESPUI.updateLabel(
							action_state_label, "Actions table is full - can't add new "
							"Z2S Action!");
						return;
					}

					previous_action_gui_state = current_action_gui_state;
					current_action_gui_state = COPY_ACTION;
					Z2S_loadAction(current_action_id, new_action);
					enableActionDetails(true);
					updateActionDetails(new_action);
					updateActionButtons();
					enableActionsTable(false);
				}
				break;


			case GUI_CB_ACTION_CHAIN_FLAG:
				{
					if ((current_action_gui_state != VIEW_ACTION) || 
							(current_action_id == -1))
						return;

					new_action_id = Z2S_findFreeActionIndex();
					if (new_action_id == -1) {
						ESPUI.updateLabel(
						  action_state_label,
						  "Actions table is full - can't add new Z2S Action!");
						return;
					}

					z2s_channel_action_t prev_action = {};
					Z2S_loadAction(current_action_id, prev_action);

					memset(&new_action, 0, sizeof(z2s_channel_action_t));
					new_action.is_enabled = true;
					new_action.src_Supla_channel = prev_action.dst_Supla_channel;
					new_action.dst_Supla_channel = 0xFF; 
					new_action.src_Supla_event = (Supla::Event)0xFFFF;
					new_action.dst_Supla_action = (Supla::Action)0xFFFF;

					snprintf(
					  new_action.action_name, ACTION_NAME_MAX_SIZE, "Chain: %s",
					  Z2S_Core::getZ2SChannelNameByChannelNumber(
					    new_action.src_Supla_channel));

					previous_action_gui_state = current_action_gui_state;
					current_action_gui_state = COPY_ACTION; 
					enableActionDetails(true);
					updateActionDetails(new_action);
					
					ESPUI.updateSelect(action_event_selector, -1);
					ESPUI.updateSelect(action_destination_channel_selector, -1);
					ESPUI.updateSelect(action_action_selector, -1);
					
					updateActionButtons();
					enableActionsTable(false);
					ESPUI.updateLabel(
					  action_state_label,"Chaining action: source channel pre-filled "
						"from previous destination!");
				}
				break;


			case GUI_CB_ACTION_NEW_FLAG:
				{

					if (current_action_gui_state != VIEW_ACTION)
						return;

					new_action_id = Z2S_findFreeActionIndex();
					if (new_action_id == -1) {

						ESPUI.updateLabel(
							action_state_label, "Actions table is full - can't add new "
							"Z2S Action!");
						return;
					} 
					else {
						
						previous_action_gui_state = current_action_gui_state;
						current_action_gui_state = NEW_ACTION;
						enableActionDetails(true);
						updateActionButtons();
						updateActionDetails(new_action, true);
						enableActionsTable(false);
					}
				}
				break;

			case GUI_CB_ACTION_SAVE_FLAG: {

					if ((current_action_gui_state != NEW_ACTION) && 
							(current_action_gui_state != EDIT_ACTION) && 
							(current_action_gui_state != COPY_ACTION))
						return;

					if (!fillActionDetails(new_action)) {
						
						ESPUI.updateLabel(
							action_state_label, "Required action data is missing!");
						return;
					}

					bool save_result = false;

					const char *save_result_success_str = "Saving Z2S Action: SUCCESS!"
					  "<br>Action has been activated!";
					const char *save_result_enabled_str = "Saving Z2S Action: SUCCESS!"
						"<br>Action has been enabled!";
					const char *save_result_disabled_str = "Saving Z2S Action: SUCCESS!"
					  "<br>Action has been disabled!";
					const char *save_result_saved_str = "Saving Z2S Action: SUCCESS!";
					const char *save_result_failed_str = "Saving Z2S Action: FAILED!";
					const char *save_result_no_changes_str = "No changes detected!";

					const char *save_result_str = new_action.is_enabled ? 
						save_result_success_str : save_result_disabled_str;

					bool send_edit = false;

					previous_action_gui_state = SAVE_ACTION;

					if ((current_action_gui_state == NEW_ACTION) || 
							(current_action_gui_state == COPY_ACTION)) {

						current_action_id = new_action_id;

						save_result = Z2S_saveAction(
						  current_action_id, new_action, CR_SAVE_REBUILD);

						if (!save_result)
							save_result_str = save_result_failed_str;

						current_action_counter = Z2S_getActionCounter(current_action_id);
					} 
					else {

						z2s_channel_action_t old_action = {};
						Z2S_loadAction(current_action_id, old_action);
						ActionCompareResult compare_result = Z2S_compareAction(
						  old_action, new_action);

						switch (compare_result) {


							case CR_SAVE_REBUILD:
								{

									Z2S_removeAction(current_action_id, old_action);
									save_result = Z2S_saveAction(
									  current_action_id, new_action, compare_result);
									if (!save_result)
										save_result_str = save_result_failed_str;

									log_i("Edit action: delete, save, activate");
								}
								break;


							case CR_SAVE_ONLY:
								{

									save_result = Z2S_saveAction(
									  current_action_id, new_action, compare_result);
									if (save_result)
										save_result_str = save_result_saved_str;
									else
										save_result_str = save_result_failed_str;

									log_i("Edit action: only save required");
								}
								break;


							case CR_SAVE_ENABLE:
								{

									save_result = Z2S_saveAction(
									  current_action_id, new_action, compare_result);
									if (save_result)
										save_result_str = save_result_enabled_str;
									else
										save_result_str = save_result_failed_str;

									log_i("Edit action: enabled.");
								}
								break;


							case CR_SAVE_DISABLE:
								{

									save_result = Z2S_saveAction(
									  current_action_id, new_action, compare_result);
									if (save_result)
										save_result_str = save_result_disabled_str;
									else
										save_result_str = save_result_failed_str;

									log_i("Edit action: disabled.");
								}
								break;


							case CR_NO_CHANGES:
								{

									save_result_str = save_result_no_changes_str;

									log_i("Edit action: no changes detected");
								}
								break;
						}
						send_edit = true;
					}

					current_action_gui_state = VIEW_ACTION;

					enableActionDetails(false);
					enableActionControls(true);
					//sprintfAction(new_action);
					//ESPUI.updateLabel(actions_table_label, working_str);
					if (send_edit)
						addGUICommand(
							gui_cmd_edit_actions_table, current_action_counter - 1);
					else
						addGUICommand(
							gui_cmd_build_actions_table, current_action_counter - 1);
					updateActionButtons();

					ESPUI.updateLabel(action_state_label, save_result_str);
				}
				break;

			case GUI_CB_ACTION_CANCEL_FLAG:
				{

					if ((current_action_gui_state != NEW_ACTION) && 
							(current_action_gui_state != EDIT_ACTION) && 
							(current_action_gui_state != COPY_ACTION))
						return;

					previous_action_gui_state = CANCEL_ACTION;
					current_action_gui_state = VIEW_ACTION;
					enableActionDetails(false);
					enableActionControls(true);
					updateActionButtons();
					ESPUI.updateLabel(action_state_label, "Changes cancelled!");
					enableActionsTable(true);
				}
				break;

			case GUI_CB_ACTION_REMOVE_FLAG:
				{

					if ((current_action_gui_state != VIEW_ACTION) || 
							(current_action_id == -1))
						return;

					previous_action_gui_state = REMOVE_ACTION;

					Z2S_loadAction(current_action_id, new_action);

					bool remove_result = Z2S_removeAction(current_action_id, new_action);
					updateActionSummary(new_action);
					current_action_gui_state = VIEW_ACTION;
					enableActionDetails(false);
					enableActionControls(true);
					updateActionButtons();

					if (remove_result)
						ESPUI.updateLabel(
						  action_state_label, "Removing Z2S Action: SUCCESS! <br>"
						  "Action has been deactivated!");
					else
						ESPUI.updateLabel(action_state_label, "Removing Z2S Action: FAILED!");
				}
				break;
		}
	}
}

/*****************************************************************************/

static bool getDeviceShortAddrLocked(
	uint8_t device_slot, uint16_t &short_addr) {

  Z2S_DevicesLock lock;

  Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
  if (!device)
    return false;

  short_addr = device->getDeviceShortAddress();
  return true;
}

/*****************************************************************************/

void saveValveProgram(uint8_t device_slot) {

  int32_t program_mode = ESPUI.getControl(
		valve_program_selector)->getValueInt();
  int32_t valve_cycles = ESPUI.getControl(valve_cycles_number)->getValueInt();

  if ((program_mode > 0) && (valve_cycles > 0)) {

    uint32_t value_32 = (program_mode == 1)
      ? ESPUI.getControl(valve_worktime_number)->getValueInt()
      : ESPUI.getControl(valve_volume_number)->getValueInt();

    uint32_t pause_time = ESPUI.getControl(valve_pause_number)->getValueInt();

    bool found = false;
    bool saved = false;
    {
      Z2S_DevicesLock lock;

      Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
      if (device) {
        found = true;
        device->setSmartValveDataProgram(program_mode, false);
        device->setSmartValveDataCycles(valve_cycles, false);
        device->setSmartValveDataValue(value_32, false);
        device->setSmartValveDataPauseTime(pause_time, false);
        saved = device->saveDeviceData();
      }
    }

    if (!found)
      return;

    if (saved)
      ESPUI.updateLabel(
        valve_info_label, "Valve program saved successfully.");
    else
      ESPUI.updateLabel(valve_info_label, "Valve program save failed.");

  } else {
    ESPUI.updateLabel(valve_info_label, "No valve program to save");
  }
}

/*****************************************************************************/

void loadValveProgram(uint8_t device_slot) {

  bool     found        = false;
  uint8_t  valve_cycles = 0;
  uint8_t  program_mode = 0;
  uint32_t value_32     = 0;
  uint32_t pause_time   = 0;

  {
    Z2S_DevicesLock lock;

    Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
    if (device) {
      found        = true;
      valve_cycles = device->getSmartValveDataCycles();
      program_mode = device->getSmartValveDataProgram();
      value_32     = device->getSmartValveDataValue();
      pause_time   = device->getSmartValveDataPauseTime();
    }
  }

  if (!found)
    return;

  if (valve_cycles > 0) {

    ESPUI.updateNumber(valve_program_selector, program_mode);
    ESPUI.updateNumber(valve_cycles_number, valve_cycles);

    if (program_mode == 1) {
      ESPUI.updateNumber(valve_worktime_number, value_32);
      ESPUI.updateNumber(valve_volume_number, 0);
    } else {
      ESPUI.updateNumber(valve_volume_number, value_32);
      ESPUI.updateNumber(valve_worktime_number, 0);
    }

    ESPUI.updateNumber(valve_pause_number, pause_time);

    ESPUI.updateLabel(
      valve_info_label, "Valve program loaded successfully.");

  } else {
    ESPUI.updateLabel(valve_info_label, "No Valve program found.");
  }
}

/*****************************************************************************/

void startValveProgram(uint8_t device_slot) {

  uint16_t short_addr = 0;
  if (!getDeviceShortAddrLocked(device_slot, short_addr))
    return;

  uint16_t attribute_id;

  switch (ESPUI.getControl(valve_program_selector)->getValueInt()) {

    case 1:
      attribute_id = SONOFF_CUSTOM_CLUSTER_TIME_IRRIGATION_CYCLE_ID;
      break;

    case 2:
      attribute_id = SONOFF_CUSTOM_CLUSTER_VOLUME_IRRIGATION_CYCLE_ID;
      break;

    default:
      return;
  }

  uint32_t value_32;
  uint8_t valve_cmd_payload[11] = {};

  valve_cmd_payload[0] = 0x0A;
  valve_cmd_payload[2] = ESPUI.getControl(valve_cycles_number)->getValueInt();

  if (attribute_id == SONOFF_CUSTOM_CLUSTER_TIME_IRRIGATION_CYCLE_ID)
    value_32 = ESPUI.getControl(valve_worktime_number)->getValueInt();
  else
    value_32 = ESPUI.getControl(valve_volume_number)->getValueInt();

  valve_cmd_payload[4] = value_32 >> 16;
  valve_cmd_payload[5] = value_32 >> 8;
  valve_cmd_payload[6] = value_32;

  value_32 = ESPUI.getControl(valve_pause_number)->getValueInt();

  valve_cmd_payload[8] = value_32 >> 16;
  valve_cmd_payload[9] = value_32 >> 8;
  valve_cmd_payload[10] = value_32;

  for (int i = 0; i < 11; i++)
    log_i("valve payload [%u] = 0x%02x", i, valve_cmd_payload[i]);

  if (zbGateway.sendAttributeWrite(
        short_addr, 1, SONOFF_CUSTOM_CLUSTER,
        attribute_id, ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING,
        sizeof(valve_cmd_payload), valve_cmd_payload, true)) {

    if (*zbGateway.getWriteAttrStatusLastResult() == ESP_ZB_ZCL_STATUS_SUCCESS)
      ESPUI.updateLabel(valve_info_label, "Valve program start success!");
    else
      ESPUI.updateLabel(valve_info_label, "Valve program start error!");
  } else
    ESPUI.updateLabel(valve_info_label, device_query_failed_str);
}

/*****************************************************************************/

void stopValveProgram(uint8_t device_slot) {

  uint16_t short_addr = 0;
  if (!getDeviceShortAddrLocked(device_slot, short_addr))
    return;

  zbGateway.sendOnOffCmd(short_addr, 1, false);
}

/*****************************************************************************/

void sendValveProgram(uint8_t device_slot, uint32_t flag_id) {

  uint16_t short_addr = 0;
  if (!getDeviceShortAddrLocked(device_slot, short_addr))
    return;

  int8_t channel_sid = SONOFF_SMART_VALVE_RUN_PROGRAM_SID;

  if (flag_id == GUI_CB_SEND_PROGRAM_2_FLAG)
    channel_sid = SONOFF_SMART_VALVE_RUN_PROGRAM_2_SID;

  auto z2s_core = Z2S_findZ2SCore(
    short_addr, ALL_ENDPOINTS,
    SONOFF_CUSTOM_CLUSTER, SUPLA_CHANNELTYPE_RELAY, channel_sid);

  if (!z2s_core) {
    log_i("no Supla channel for Sonoff program run");
    return;
  }

  switch (ESPUI.getControl(valve_program_selector)->getValueInt()) {

    case 1: {
      z2s_core->setSmartValveProgram(1);
      z2s_core->setSmartValveValue(
        ESPUI.getControl(valve_worktime_number)->getValueInt());

      msgZ2SDeviceVirtualRelayValue(
        z2s_core->getZ2SElementPtr(), VRV_S8_ID, 1);

      msgZ2SDeviceVirtualRelayValue(
        z2s_core->getZ2SElementPtr(), VRV_S32_ID,
        ESPUI.getControl(valve_worktime_number)->getValueInt());
    } break;

    case 2: {
      z2s_core->setSmartValveProgram(2);
      z2s_core->setSmartValveValue(
        ESPUI.getControl(valve_volume_number)->getValueInt());

      msgZ2SDeviceVirtualRelayValue(
        z2s_core->getZ2SElementPtr(), VRV_S8_ID, 2);

      msgZ2SDeviceVirtualRelayValue(
        z2s_core->getZ2SElementPtr(), VRV_S32_ID,
        ESPUI.getControl(valve_volume_number)->getValueInt());
    } break;

    default: {
      z2s_core->setSmartValveProgram(0);
      z2s_core->setSmartValveCycles(0);
      z2s_core->setSmartValveValue(0);

      msgZ2SDeviceVirtualRelayValue(
        z2s_core->getZ2SElementPtr(), VRV_S8_ID, 0);
      return;
    } break;
  }

  z2s_core->setSmartValveCycles(
    ESPUI.getControl(valve_cycles_number)->getValueInt());

  if (z2s_core->setSmartValvePauseTime(
        ESPUI.getControl(valve_pause_number)->getValueInt()))
    ESPUI.updateLabel(
      valve_info_label, "Valve program send to Supla channel.");

  msgZ2SDeviceVirtualRelayValue(
    z2s_core->getZ2SElementPtr(), VRV_U8_ID,
    ESPUI.getControl(valve_cycles_number)->getValueInt());

  msgZ2SDeviceVirtualRelayValue(
    z2s_core->getZ2SElementPtr(), VRV_U32_ID,
    ESPUI.getControl(valve_pause_number)->getValueInt());
}

/*****************************************************************************/

void saveDualValveProgram(uint8_t device_slot) {

  int32_t channel_id = ESPUI.getControl(DV_CHANNEL_SELECTOR)->getValueInt();
  int32_t program_id = ESPUI.getControl(DV_PROGRAM_SELECTOR)->getValueInt();

  if ((channel_id > 0) && (program_id >= 0)) {

    uint16_t total_duration      = ESPUI.getControl(
			DV_TOTAL_DURATION)->getValueInt();
    uint16_t irrigation_duration = ESPUI.getControl(
			DV_IRRIGATION_DURATION)->getValueInt();
    uint16_t pause_duration      = ESPUI.getControl(
			DV_PAUSE_TIME)->getValueInt();
    uint16_t irrigation_volume   = ESPUI.getControl(
			DV_VOLUME)->getValueInt();
    uint16_t fail_safe_duration  = ESPUI.getControl(
			DV_FAILSAFE_TIME)->getValueInt();

    bool found = false;
    bool saved = false;
    {
      Z2S_DevicesLock lock;

      Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
      if (device) {
        found = true;
        device->setSmartDualValveDataChannelId(channel_id, false);
        device->setSmartDualValveDataProgramId(program_id, false);
        device->setSmartDualValveDataTotalDuration(total_duration, false);
        device->setSmartDualValveDataIrrigationDuration(
					irrigation_duration, false);
        device->setSmartDualValveDataPauseDuration(pause_duration, false);
        device->setSmartDualValveDataIrrigationVolume(
					irrigation_volume, false);
        device->setSmartDualValveDataFailSafeDuration(
					fail_safe_duration, false);
        saved = device->saveDeviceData();
      }
    }

    if (!found)
      return;

    if (saved)
      ESPUI.updateLabel(DV_INFO_LABEL, "Valve program saved successfully.");
    else
      ESPUI.updateLabel(DV_INFO_LABEL, "Valve program save failed.");

  } else {
    ESPUI.updateLabel(DV_INFO_LABEL, "No valve program to save");
  }
}

/*****************************************************************************/

void loadDualValveProgram(uint8_t device_slot) {

  bool     found               = false;
  uint8_t  channel_id          = 0;
  uint8_t  program_id          = 0;
  uint16_t total_duration      = 0;
  uint16_t irrigation_duration = 0;
  uint16_t pause_duration      = 0;
  uint16_t irrigation_volume   = 0;
  uint16_t fail_safe_duration  = 0;

  {
    Z2S_DevicesLock lock;

    Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
    if (device) {
      found               = true;
      channel_id          = device->getSmartDualValveDataChannelId();
      program_id          = device->getSmartDualValveDataProgramId();
      total_duration      = device->getSmartDualValveDataTotalDuration();
      irrigation_duration = device->getSmartDualValveDataIrrigationDuration();
      pause_duration      = device->getSmartDualValveDataPauseDuration();
      irrigation_volume   = device->getSmartDualValveDataIrrigationVolume();
      fail_safe_duration  = device->getSmartDualValveDataFailSafeDuration();
    }
  }

  if (!found)
    return;

  if (channel_id > 0) {

    ESPUI.updateNumber(DV_CHANNEL_SELECTOR, channel_id);
    ESPUI.updateNumber(DV_PROGRAM_SELECTOR, program_id);
    ESPUI.updateNumber(DV_TOTAL_DURATION, total_duration);
    ESPUI.updateNumber(DV_IRRIGATION_DURATION, irrigation_duration);
    ESPUI.updateNumber(DV_PAUSE_TIME, pause_duration);
    ESPUI.updateNumber(DV_VOLUME, irrigation_volume);
    ESPUI.updateNumber(DV_FAILSAFE_TIME, fail_safe_duration);

    ESPUI.updateLabel(DV_INFO_LABEL, "Valve program loaded successfully.");

  } else {
    ESPUI.updateLabel(DV_INFO_LABEL, "No valve program to load");
  }
}

/*****************************************************************************/

void startDualValveProgram(uint8_t device_slot) {

  uint16_t short_addr = 0;
  if (!getDeviceShortAddrLocked(device_slot, short_addr))
    return;

  int16_t endpoint_id = ESPUI.getControl(DV_CHANNEL_SELECTOR)->getValueInt();
  int16_t program_id  = ESPUI.getControl(DV_PROGRAM_SELECTOR)->getValueInt();

  if ((endpoint_id < 1) || (program_id < 0)) {
    ESPUI.updateLabel(DV_INFO_LABEL, "Select channel and program!");
    return;
  }

  uint8_t dual_valve_cmd_payload[15] = {};

  dual_valve_cmd_payload[0] = ESP_ZB_ZCL_ATTR_TYPE_U8;
  dual_valve_cmd_payload[1] = 0x0C;
  dual_valve_cmd_payload[3] = program_id;

  uint16_t value_16 = ESPUI.getControl(DV_TOTAL_DURATION)->getValueInt();
  dual_valve_cmd_payload[4] = value_16 >> 8;
  dual_valve_cmd_payload[5] = value_16;

  value_16 = ESPUI.getControl(DV_IRRIGATION_DURATION)->getValueInt();
  dual_valve_cmd_payload[6] = value_16 >> 8;
  dual_valve_cmd_payload[7] = value_16;

  value_16 = ESPUI.getControl(DV_PAUSE_TIME)->getValueInt();
  dual_valve_cmd_payload[8] = value_16 >> 8;
  dual_valve_cmd_payload[9] = value_16;

  dual_valve_cmd_payload[10] = 0x01;  // liters

  value_16 = ESPUI.getControl(DV_VOLUME)->getValueInt();
  dual_valve_cmd_payload[11] = value_16 >> 8;
  dual_valve_cmd_payload[12] = value_16;

  value_16 = ESPUI.getControl(DV_FAILSAFE_TIME)->getValueInt();
  dual_valve_cmd_payload[13] = value_16 >> 8;
  dual_valve_cmd_payload[14] = value_16;

  if (zbGateway.sendAttributeWriteExt(
        short_addr, 1, SONOFF_CUSTOM_CLUSTER,
        SONOFF_CUSTOM_CLUSTER_MANUAL_DEFAULT_SETTINGS_ID,
        ESP_ZB_ZCL_ATTR_TYPE_ARRAY, sizeof(dual_valve_cmd_payload),
        dual_valve_cmd_payload, true)) {

    if (*zbGateway.getWriteAttrStatusLastResult() ==
        ESP_ZB_ZCL_STATUS_SUCCESS) {

      ESPUI.updateLabel(DV_INFO_LABEL, "Valve settings updated! Starting...");
      zbGateway.sendOnOffCmd(short_addr, endpoint_id, true);

    } else {
      ESPUI.updateLabel(
        DV_INFO_LABEL, "Valve settings update failed! Try again!");
    }
  } else {
    ESPUI.updateLabel(DV_INFO_LABEL, device_query_failed_str);
  }
}

/*****************************************************************************/

void stopDualValveProgram(uint8_t device_slot) {

  uint16_t short_addr = 0;
  if (!getDeviceShortAddrLocked(device_slot, short_addr))
    return;

  zbGateway.sendOnOffCmd(short_addr, 1, false);
}

/*****************************************************************************/

void sendDualValveProgram(uint8_t device_slot, uint32_t flag_id) {

  uint16_t short_addr = 0;
  if (!getDeviceShortAddrLocked(device_slot, short_addr))
    return;

  int16_t endpoint_id = ESPUI.getControl(DV_CHANNEL_SELECTOR)->getValueInt();
  int16_t program_id  = ESPUI.getControl(DV_PROGRAM_SELECTOR)->getValueInt();

  if ((endpoint_id < 1) || (program_id < 0)) {
    ESPUI.updateLabel(DV_INFO_LABEL, "Select channel and program!");
    return;
  }

  int8_t channel_sid = SONOFF_SMART_VALVE_RUN_PROGRAM_SID;

  if (flag_id == GUI_CB_SEND_PROGRAM_2_FLAG)
    channel_sid = SONOFF_SMART_VALVE_RUN_PROGRAM_2_SID;

  auto z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint_id,
    SONOFF_CUSTOM_CLUSTER, SUPLA_CHANNELTYPE_RELAY, channel_sid);

  if (!z2s_core) {
    log_i("no Supla channel for upload Sonoff dual valve program");
    return;
  }

  bool save_success = false;

  save_success = z2s_core->setSmartDualValveProgramId(program_id);

  save_success &= z2s_core->setSmartDualValveTotalDurationTime(
    ESPUI.getControl(DV_TOTAL_DURATION)->getValueInt());

  save_success &= z2s_core->setSmartDualValveIrrigationDurationTime(
    ESPUI.getControl(DV_IRRIGATION_DURATION)->getValueInt());

  save_success &= z2s_core->setSmartDualValveIrrigationPauseTime(
    ESPUI.getControl(DV_PAUSE_TIME)->getValueInt());

  save_success &= z2s_core->setSmartDualValveIrrigationVolume(
    ESPUI.getControl(DV_VOLUME)->getValueInt());

  save_success &= z2s_core->setSmartDualValveFailSafeTime(
    ESPUI.getControl(DV_FAILSAFE_TIME)->getValueInt());

  if (save_success)
    ESPUI.updateLabel(DV_INFO_LABEL, "Program saved in Supla channel");
}

/*****************************************************************************/

void valveCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP)
		addGUICommand(gui_cmd_valve_callback, (int32_t)(uint32_t)param);
}

/*****************************************************************************/

void valveCallbackMain(int32_t raw_flag_id) {

	int32_t selected_slot =
	  ESPUI.getControl(advanced_device_selector)->getValueInt();
	if (selected_slot < 0)
		return;

	uint8_t device_slot = (uint8_t)selected_slot;
	uint32_t flag_id = (uint32_t)raw_flag_id;

	log_i(
		"device_selector value %u, param id %lu", device_slot, 
		(unsigned long)flag_id);

	uint32_t device_desc_id = 0;
	uint16_t short_addr     = 0;

	{
		Z2S_DevicesLock lock;

		Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
		if (!device)
			return;

		device_desc_id = device->getDeviceDescId();
		short_addr     = device->getDeviceShortAddress();
	}

	switch (flag_id) {

		case GUI_CB_SAVE_PROGRAM_FLAG: {  //save valve program

			switch (device_desc_id) {

				case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE:

					saveValveProgram(device_slot);
					break;

				case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE:

					saveDualValveProgram(device_slot);
					break;
			}
		} break;

		case GUI_CB_LOAD_PROGRAM_FLAG: {  //load valve program

			switch (device_desc_id) {

				case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE:

					loadValveProgram(device_slot);
					break;

				case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE:

					loadDualValveProgram(device_slot);
					break;
			}
		} break;

		case GUI_CB_START_PROGRAM_FLAG: {  //start valve program

			switch (device_desc_id) {

				case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE:

					startValveProgram(device_slot);
					break;

				case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE:

					startDualValveProgram(device_slot);
					break;
			}
		} break;

		case GUI_CB_STOP_PROGRAM_FLAG: {  //stop valve program

			switch (device_desc_id) {

				case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE:

					stopValveProgram(device_slot);
					break;

				case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE:

					stopDualValveProgram(device_slot);
					break;
			}
		} break;

		case GUI_CB_SEND_PROGRAM_FLAG:
		case GUI_CB_SEND_PROGRAM_2_FLAG: {

			switch (device_desc_id) {

				case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE:

					sendValveProgram(device_slot, flag_id);
					break;

				case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE:

					sendDualValveProgram(device_slot, flag_id);
					break;
			}
		} break;


		case GUI_CB_SEND_RINGTONE_FLAG: {  //write gas detector alarm ringtone

			int16_t gas_alarm_ringtone =
				ESPUI.getControl(gas_alarm_ringtone_selector)->getValueInt();

			if (gas_alarm_ringtone >= 0) {

				current_Tuya_payload_label = gas_alarm_Tuya_payload_label;

				if (sendTuyaRequestCmdEnum8(
							short_addr, 1, TUYA_GAS_DETECTOR_RINGTONE_DP,
							gas_alarm_ringtone, CUSTOM_CMD_SYNC))
					ESPUI.updateLabel(gas_alarm_info_label, "New ringtone sent");
				else
					ESPUI.updateLabel(gas_alarm_info_label, device_query_failed_str);
			} else
				ESPUI.updateLabel(gas_alarm_info_label, "Select ringtone to send.");
		} break;

		case GUI_CB_SEND_TIME_FLAG: {  //write gas detector alarm duration

			int32_t gas_alarm_time =
				ESPUI.getControl(gas_alarm_time_number)->getValueInt();

			if (gas_alarm_time >= 0) {

				current_Tuya_payload_label = gas_alarm_Tuya_payload_label;

				if (sendTuyaRequestCmdValue32(
							short_addr, 1, TUYA_GAS_DETECTOR_ALARM_TIME_DP,
							gas_alarm_time, CUSTOM_CMD_SYNC))
					ESPUI.updateLabel(gas_alarm_info_label, "New alarm time sent");
				else
					ESPUI.updateLabel(gas_alarm_info_label, device_query_failed_str);
			} else
				ESPUI.updateLabel(
					gas_alarm_info_label, "Enter alarm duration to send.");
		} break;

		case GUI_CB_SELF_TEST_FLAG: {  //gas detector self test cmd

			current_Tuya_payload_label = gas_alarm_Tuya_payload_label;

			if (sendTuyaRequestCmdBool(
						short_addr, 1, TUYA_GAS_DETECTOR_SELF_TEST_RESULT_DP,
						true, CUSTOM_CMD_SYNC))
				ESPUI.updateLabel(gas_alarm_info_label, "Self-test command sent");
			else
				ESPUI.updateLabel(gas_alarm_info_label, device_query_failed_str);
		} break;

		case GUI_CB_SILENCE_FLAG: {  //gas detector silence cmd

			current_Tuya_payload_label = gas_alarm_Tuya_payload_label;

			if (sendTuyaRequestCmdBool(
						short_addr, 1, TUYA_GAS_DETECTOR_SILENCE_DP,
						true, CUSTOM_CMD_SYNC))
				ESPUI.updateLabel(gas_alarm_info_label, "Silence command sent");
			else
				ESPUI.updateLabel(gas_alarm_info_label, device_query_failed_str);
		} break;


		case GUI_CB_SEND_MELODY_FLAG: {  //send moes alarm melody

			int16_t moes_alarm_melody = ESPUI.getControl(
				moes_alarm_melody_selector)->getValueInt();

			if (moes_alarm_melody >= 0) {

				current_Tuya_payload_label = moes_alarm_Tuya_payload_label;

				if (sendTuyaRequestCmdEnum8(
							short_addr, 1, MOES_ALARM_MELODY_DP, moes_alarm_melody,
							CUSTOM_CMD_SYNC))
					ESPUI.updateLabel(moes_alarm_info_label, "New melody sent");
				else
					ESPUI.updateLabel(moes_alarm_info_label, device_query_failed_str);
			} else
				ESPUI.updateLabel(moes_alarm_info_label, "Select melody to send.");
		} break;


		case GUI_CB_SEND_VOLUME_FLAG: {  //send moes alarm volume

			int16_t moes_alarm_volume = ESPUI.getControl(
				moes_alarm_volume_number)->getValueInt();

			if (moes_alarm_volume >= 0) {

				current_Tuya_payload_label = moes_alarm_Tuya_payload_label;

				if (sendTuyaRequestCmdEnum8(
							short_addr, 1, MOES_ALARM_VOLUME_DP, moes_alarm_volume,
							CUSTOM_CMD_SYNC))
					ESPUI.updateLabel(moes_alarm_info_label, "New volume sent");
				else
					ESPUI.updateLabel(moes_alarm_info_label, device_query_failed_str);
			} else
				ESPUI.updateLabel(moes_alarm_info_label, "Enter volume to send.");
		} break;

		case GUI_CB_SEND_DURATION_FLAG: {  //send moes alarm duration

			int32_t moes_alarm_duration = ESPUI.getControl(
				moes_alarm_duration_number)->getValueInt();

			if (moes_alarm_duration >= 0) {

				current_Tuya_payload_label = moes_alarm_Tuya_payload_label;

				if (sendTuyaRequestCmdValue32(
							short_addr, 1, MOES_ALARM_DURATION_DP, moes_alarm_duration,
							CUSTOM_CMD_SYNC))
					ESPUI.updateLabel(
						moes_alarm_info_label, "New alarm duration sent");
				else
					ESPUI.updateLabel(moes_alarm_info_label, device_query_failed_str);
			} else
				ESPUI.updateLabel(moes_alarm_info_label, "Enter alarm duration to send.");
		} break;
	
	}
}

/*****************************************************************************/

void TuyaDeviceSelectorCallback(BasicControl *sender, int type, void *param) {

	int32_t device_slot = (sender) ? sender->getValueInt() : type;

	if (device_slot == current_Tuya_device_id) {
		return;
	}

	addGUICommand(gui_cmd_Tuya_device_callback, device_slot);
}

/*****************************************************************************/

void TuyaDeviceSelectorCmd(int32_t device_slot) {

	char general_purpose_gui_buffer[512] = {};

	current_Tuya_device_id = device_slot;

	if (device_slot >= 0) {

		Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(
			device_slot);

		enableTuyaDevicesControls(true);

		sprintf_P(
		  general_purpose_gui_buffer, "<b><i>Manufacturer name</i></b> %s <b>| "
			"<i>model ID</b></i> %s", z2s_device->getManufacturerName(),
		  z2s_device->getModelName());

		updateLabel_P(
		  Tuya_devices_tab_controls_table[Tuya_device_info_label],
		  general_purpose_gui_buffer);
		sortTuyaDatapointsSelectorsMain();


	} else {

		sortTuyaDatapointsSelectorsMain();
		enableTuyaDevicesControls(false);
	}
}

/*****************************************************************************/

void addLocalVirtualRelayCallback(
  BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(gui_cmd_add_virtual_relay);
	}
}

/*****************************************************************************/

void addLocalChannelCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		uint32_t gui_command = (uint32_t)param;

		addGUICommand((gui_commands)gui_command);
	}
}

/*****************************************************************************/

void scanOneWireCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(
		  gui_cmd_scan_onewire,
		  ESPUI.getControl(onewire_pin_number)->getValueInt());
	}
}

/*****************************************************************************/

// Lists the DS18B20 sensors on one GPIO: address, temperature and the local
// DS18B20 channel that uses it. Runs from the GUI commands loop, never from
// the web server task: a conversion blocks for up to 750 ms.
static void scanOneWireMain(int32_t pin) {

	static constexpr size_t kBufLen = 1024;
	char *buf = (char *)malloc(kBufLen);

	if (!buf) {
		ESPUI.updateLabel(lah_status_label, "1-Wire scan: out of memory");
		return;
	}

	if (!Z2S_isOneWirePinUsable(pin)) {

		snprintf(buf, kBufLen,
		         "1-Wire scan: GPIO %ld can't be used (flash, PSRAM, USB, "
		         "console, button, LED or C6 link pin)", (long)pin);
		ESPUI.updateLabel(lah_status_label, buf);
		free(buf);
		return;
	}

	// Reuse the bus of an existing DS18B20 channel; otherwise open a temporary
	// one that is closed again when this function returns.
	Supla::Sensor::Z2S_OneWireBus *bus =
	  Supla::Sensor::Z2S_DS18B20::findBus((uint8_t)pin);

	OneWire *tmp_wire = nullptr;
	DallasTemperature *tmp_sensors = nullptr;
	DallasTemperature *sensors = nullptr;

	if (bus) {
		bus->scanBus();               // also picks up newly connected sensors
		sensors = &bus->sensors;
	} else {
		tmp_wire = new (std::nothrow) OneWire((uint8_t)pin);
		tmp_sensors = tmp_wire ? new (std::nothrow) DallasTemperature(tmp_wire)
		                       : nullptr;
		if (!tmp_sensors) {
			delete tmp_wire;
			ESPUI.updateLabel(lah_status_label, "1-Wire scan: out of memory");
			free(buf);
			return;
		}
		tmp_sensors->begin();
		sensors = tmp_sensors;
	}

	uint8_t count = sensors->getDeviceCount();

	if (count > 0) {
		sensors->setWaitForConversion(true);
		sensors->requestTemperatures();
		sensors->setWaitForConversion(false);
		if (bus)
			bus->lastReadTime = millis();   // channels publish these values
	}

	size_t pos = snprintf(
	  buf, kBufLen, "1-Wire scan, GPIO %ld: %u sensor(s)%s", (long)pin, count,
	  (count && sensors->isParasitePowerMode()) ? ", parasite power" : "");

	if (count == 0)
		pos += snprintf(buf + pos, kBufLen - pos,
		                "<br>Check 3.3 V, GND and the 4.7 kOhm pull-up "
		                "between DATA and 3.3 V.");

	log_i("1-Wire scan GPIO %ld: %u sensor(s)", (long)pin, count);

	for (uint8_t i = 0; (i < count) && (pos < kBufLen - 1); i++) {

		DeviceAddress address;

		if (!sensors->getAddress(address, i))
			continue;

		char addr_str[17];
		bytesToHex(address, addr_str, sizeof(addr_str));

		char temp_str[16];
		float t = sensors->getTempC(address);

		if ((t == DEVICE_DISCONNECTED_C) || (t == 85.0f))
			snprintf(temp_str, sizeof(temp_str), "no reading");
		else
			snprintf(temp_str, sizeof(temp_str), "%.1f &deg;C", t);

		// The DS18B20 channel on this pin with this address. A channel with no
		// address reads the sensor at index 0.
		Z2S_Core *owner = nullptr;

		for (auto *z2s_core : Z2S_Cores) {

			if (!z2s_core->isLocalDS18B20() ||
			    (z2s_core->getLocalDS18B20GpioPin() != pin))
				continue;

			uint8_t *ch_addr = z2s_core->getLocalDS18B20Address();

			if ((ch_addr && (memcmp(ch_addr, address, 8) == 0)) ||
			    (!ch_addr && (i == 0))) {
				owner = z2s_core;
				break;
			}
		}

		char owner_str[64];

		if (owner)
			snprintf(owner_str, sizeof(owner_str), "channel #%u %s",
			         owner->getZ2SChannelNumber(), owner->getZ2SChannelName());
		else
			snprintf(owner_str, sizeof(owner_str), "free");

		pos += snprintf(buf + pos, kBufLen - pos, "<br>%u. %s &nbsp; %s &nbsp; %s",
		                i + 1, addr_str, temp_str, owner_str);

		log_i("  %u. %s %s %s", i + 1, addr_str, temp_str,
		      owner ? owner->getZ2SChannelName() : "free");
	}

	ESPUI.updateLabel(lah_status_label, buf);

	free(buf);
	delete tmp_sensors;
	delete tmp_wire;

	// a temporary bus leaves the pin as a plain input
	if (!bus)
		pinMode(pin, INPUT);
}

/*****************************************************************************/

void addLocalVirtualBinaryCallback(
  BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(gui_cmd_add_virtual_binary);
	}
}

/*****************************************************************************/

void addLocalRemoteRelayCallback(
  BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(gui_cmd_add_remote_relay);
	}
}

/*****************************************************************************/

void addLocalRemoteThermometerCallback(
  BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(gui_cmd_add_remote_thermometer);
	}
}

/*****************************************************************************/

void addLocalVirtualHvacCallback(
  BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(gui_cmd_add_virtual_hvac);
	}
}

/*****************************************************************************/

void addLocalVirtualThermhygrometerCallback(
  BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(gui_cmd_add_virtual_thermhygrometer);
	}
}

/*****************************************************************************/

void addSwitchbotCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		switch ((uint32_t)param) {


			case GUI_CB_ADD_SB_1X_FLAG:

				addGUICommand(gui_cmd_add_switchbot_1x);
				break;


			case GUI_CB_ADD_SB_2X_FLAG:

				addGUICommand(gui_cmd_add_switchbot_2x);
				break;
		}
	}
}

/*****************************************************************************/

void saveSwitchbotCallback(BasicControl *sender, int type, void *param) {

	if (type == B_UP) {

		addGUICommand(gui_cmd_save_switchbot_data);
	}
}

/*****************************************************************************/

void GUI_onTuyaCustomClusterReceive(
  uint8_t command_id, uint16_t payload_size, uint8_t *payload_data) {

	// Runs on the Zigbee task (C6) or a Gemini task (S3): only formats the
	// text and queues it - the label is updated on loopTask.
	if (!GUIstarted || (current_Tuya_payload_label == 0) || !payload_data)
		return;

	// tsn (2) + dp id + dp type + dp size (2)
	if (payload_size < 6)
		return;

	Tuya_dp_zcl_payload_t *Tuya_dp_zcl_payload =
	  (Tuya_dp_zcl_payload_t *)payload_data;

	if (Tuya_dp_zcl_payload->dp_id != Tuya_custom_cmd_dp)
		return;

	int32_t dp_value = getTuyaDPValue(Tuya_dp_zcl_payload);

	// Long raw datapoints (schedules, IR...) used to overflow a 255 B stack
	// buffer here: show at most TUYA_PAYLOAD_HEX_MAX bytes.
	char payload_text[sizeof(s_tuya_payload_text)];
	size_t text_len = 0;
	const uint16_t shown_bytes = (payload_size > TUYA_PAYLOAD_HEX_MAX)
	  ? TUYA_PAYLOAD_HEX_MAX : payload_size;

	payload_text[text_len++] = '{';
	for (uint16_t payload_idx = 0; payload_idx < shown_bytes; payload_idx++) {

		int n = snprintf(
		  payload_text + text_len, sizeof(payload_text) - text_len, "%02X%s",
		  payload_data[payload_idx], (payload_idx + 1 < shown_bytes) ? "," : "");
		if (n < 0 || (size_t)n >= sizeof(payload_text) - text_len)
			break;
		text_len += n;
	}
	snprintf(
	  payload_text + text_len, sizeof(payload_text) - text_len,
	  "%s} <br>datapoint id 	 = %u(0x%02X)<br>datapoint value = %u(0x%08X)",
	  (shown_bytes < payload_size) ? ",..." : "",
	  (unsigned)Tuya_dp_zcl_payload->dp_id, (unsigned)Tuya_dp_zcl_payload->dp_id,
	  (unsigned)dp_value, (unsigned)dp_value);

	portENTER_CRITICAL(&s_tuya_payload_mux);
	memcpy(s_tuya_payload_text, payload_text, sizeof(s_tuya_payload_text));
	portEXIT_CRITICAL(&s_tuya_payload_mux);

	addGUICommand(gui_cmd_tuya_payload_received);
}

/*****************************************************************************/

void GUI_onLastBindingFailure(bool binding_failed) {

	char general_purpose_gui_buffer[512] = {};

	sprintf_P(
	  general_purpose_gui_buffer,
	  "Unknown model %s::%s, no binding is possible",
	  zbGateway.getQueryBasicClusterData()->zcl_manufacturer_name,
	  zbGateway.getQueryBasicClusterData()->zcl_model_name);

	updateLabel_P(zigbee_last_binding_result_label, general_purpose_gui_buffer);
}

/*****************************************************************************/

void GUI_onZigbeeOpenNetwork(bool is_network_open) {

	// Runs on the Zigbee task (C6) or a Gemini task (S3): queue it, the
	// switch is updated on loopTask.
	if (GUIstarted && (pairing_mode_switcher < 0xFFFF))
		addGUICommand(gui_cmd_zigbee_network_open, is_network_open ? 1 : 0);
}

/*****************************************************************************/

void irDeviceSelectorCallback(BasicControl *sender, int type, void *param) {

	int32_t device_slot = (sender) ? sender->getValueInt() : type;
	
	if (device_slot == current_ir_device_id) {
		
		return;
	}
	
	addGUICommand(gui_cmd_ir_device_callback, device_slot);
}

/*****************************************************************************/

void irDeviceSelectorCmd(int32_t device_slot) {

	char buf[256] = {};
	current_ir_device_id = device_slot;

	ir_code_learning_gui_active = false;

	if (device_slot >= 0) {
		Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_slot);
		if (z2s_device) {
			snprintf_P(
			  buf, sizeof(buf),
			  "<b><i>Manufacturer name</i></b> %s <b>| <i>model ID</i></b> %s "
			  "<b>| <i>Short addr</i></b> 0x%04X",
			  z2s_device->getManufacturerName(), z2s_device->getModelName(),
			  z2s_device->getDeviceShortAddress());
			updateLabel_P(ir_device_info_label, buf);
		}
	} else {
		updateLabel_C(ir_device_info_label, three_dots_str);
	}

	updateIrCodeButtons();
}

/*****************************************************************************/

void irCodesTableCallback(BasicControl *sender, int type, void *param) {

	if (type != B_UP) return;

	z2s_ir_code_t ir_code = {};

	switch ((uint32_t)param) {


		case GUI_CB_IR_CODE_NEW_FLAG: {

			if (current_ir_gui_state != VIEW_IR_CODE) return;
			new_ir_code_id = irCodesStorage.findFreeIndex();
			if (new_ir_code_id < 0) {
				ESPUI.updateLabel(ir_code_state_label, "IR codes storage is full!");
				return;
			}
			current_ir_gui_state = NEW_IR_CODE;
			enableIrCodeDetails(true);
			if (strlen(getLearnedIrCodeBase64()) > 0) {
				ESPUI.updateText(ir_code_base64_text, getLearnedIrCodeBase64());
			}
			updateIrCodeButtons();
			enableIrTable(false);
		} break;


		case GUI_CB_IR_CODE_EDIT_FLAG: {
			
			if (current_ir_gui_state != VIEW_IR_CODE || current_ir_code_id < 0) 
				return;
			
			if (!irCodesStorage.load(current_ir_code_id, ir_code)) 
				return;

			current_ir_gui_state = EDIT_IR_CODE;
			enableIrCodeDetails(true);
			ESPUI.updateText(ir_code_name_text, ir_code.ir_code_name);
			ESPUI.updateText(ir_code_base64_text, ir_code.ir_code_base64);
			updateIrCodeButtons();
			enableIrTable(false);
		} break;


		case GUI_CB_IR_CODE_COPY_FLAG: {

			if (current_ir_gui_state != VIEW_IR_CODE || current_ir_code_id < 0) 
				return;
			
			new_ir_code_id = irCodesStorage.findFreeIndex();
			
			if (new_ir_code_id < 0) {
				
				ESPUI.updateLabel(ir_code_state_label, "IR codes storage is full!");
				return;
			}

			if (!irCodesStorage.load(current_ir_code_id, ir_code)) 
				return;

			current_ir_gui_state = COPY_IR_CODE;
			enableIrCodeDetails(true);
			ESPUI.updateText(ir_code_name_text, ir_code.ir_code_name);
			ESPUI.updateText(ir_code_base64_text, ir_code.ir_code_base64);
			updateIrCodeButtons();
			enableIrTable(false);
		} break;


		case GUI_CB_IR_CODE_SAVE_FLAG: {

			if (current_ir_gui_state == VIEW_IR_CODE) 
				return;

			const char *name_str = ESPUI.getControl(
				ir_code_name_text)->getValueCstr();
			const char *b64_str = ESPUI.getControl(
				ir_code_base64_text)->getValueCstr();

			if (strlen(name_str) == 0 || strlen(b64_str) == 0) {
				ESPUI.updateLabel(
					ir_code_state_label, "Name and Base64 code are required!");
				return;
			}

			size_t name_len = mbstrnlen(name_str, IR_CODE_NAME_MAX_SIZE - 1);
			strncpy(ir_code.ir_code_name, name_str, name_len);
			ir_code.ir_code_name[name_len] = '\0';

			strncpy(ir_code.ir_code_base64, b64_str, IR_CODE_BASE64_MAX_SIZE - 1);
			ir_code.ir_code_base64[IR_CODE_BASE64_MAX_SIZE - 1] = '\0';

			bool is_edit = (current_ir_gui_state == EDIT_IR_CODE);
			int16_t target_slot = is_edit ? current_ir_code_id : new_ir_code_id;

			if (irCodesStorage.save(target_slot, ir_code)) {
				
				current_ir_code_id = target_slot;
				current_ir_code_counter = irCodesStorage.getCounter(
					current_ir_code_id);
				ESPUI.updateLabel(ir_code_state_label, "IR code saved successfully!");
			} 
			else {
				
				ESPUI.updateLabel(ir_code_state_label, "Saving IR code FAILED!");
			}

			current_ir_gui_state = VIEW_IR_CODE;
			enableIrCodeDetails(false);

			if (is_edit) {
				addGUICommand(
					gui_cmd_edit_ir_codes_table, current_ir_code_counter - 1);
			} else {
				addGUICommand(
					gui_cmd_build_ir_codes_table, current_ir_code_counter - 1);
			}
			updateIrCodeButtons();
		} break;


		case GUI_CB_IR_CODE_CANCEL_FLAG: {
        
        if (ir_code_learning_gui_active) {
          ir_code_learning_gui_active = false;

          if (current_ir_device_id >= 0) {
            addGUICommand(gui_cmd_learn_ir_code, -(current_ir_device_id + 1));
          }

          if (current_ir_gui_state == VIEW_IR_CODE) {
            enableIrTable(true);
          }
          updateIrCodeButtons();
          ESPUI.updateLabel(ir_code_state_label, "IR learning cancelled!");
          return;
        }

        if ((current_ir_gui_state != NEW_IR_CODE) &&
            (current_ir_gui_state != EDIT_IR_CODE) &&
            (current_ir_gui_state != COPY_IR_CODE))
          return;

        current_ir_gui_state = VIEW_IR_CODE;
        enableIrCodeDetails(false);
        enableIrTable(true);
        updateIrCodeButtons();
        ESPUI.updateLabel(ir_code_state_label, "Changes cancelled!");
      } break;


		case GUI_CB_IR_CODE_LEARN_FLAG: {

        if (current_ir_device_id < 0 || ir_code_learning_gui_active)
          return;

        if (current_ir_gui_state == VIEW_IR_CODE &&
            irCodesStorage.findFreeIndex() == -1) {
          ESPUI.updateLabel(
            ir_code_state_label,
            "IR codes storage is full - cannot learn new code!");
          return;
        }

        ir_code_learning_gui_active = true;
        enableIrTable(false);
        updateIrCodeButtons();

        ESPUI.updateLabel(
          ir_code_state_label,
          "Waiting for IR signal... Point remote at IR device and press a "
          "button (or click CANCEL to abort).");

        addGUICommand(gui_cmd_learn_ir_code, current_ir_device_id);
      } break;


			case GUI_CB_IR_CODE_SEND_FLAG: {
				
        if (current_ir_device_id < 0 || current_ir_code_id < 0) {
          ESPUI.updateLabel(
						ir_code_state_label, "Select a device and an IR code first!");
          return;
        }

        ESPUI.updateLabel(ir_code_state_label, "Sending IR code to device...");
        addGUICommand(gui_cmd_send_ir_code, current_ir_code_id);
      } break;


			case GUI_CB_IR_CODE_REMOVE_FLAG: {

        if (current_ir_code_id < 0) {
          ESPUI.updateLabel(
						ir_code_state_label, "Select an IR code to delete first!");
          return;
        }

				addGUICommand(gui_cmd_delete_ir_code, current_ir_code_id);
        
      } break;
	}
}

/*****************************************************************************/

void GUI_onIrCodeLearned() {

	if (GUIstarted)
		addGUICommand(gui_cmd_ir_code_learned);
}

/*****************************************************************************/

/*****************************************************************************/

void addPushoverMessagesTableJsonRow(
  char *buffer, size_t max_size, size_t &offset, int16_t slot_id,
  z2s_pushover_message_t &message, bool is_first) {

  char preview_buf[128] = {};

  size_t text_len = strlen(message.pushover_message_text);
  size_t copy_len = (text_len > 120)
  	? mbstrnlen(message.pushover_message_text, 120) : text_len;

  memcpy(preview_buf, message.pushover_message_text, copy_len);
  preview_buf[copy_len] = '\0';
  if (text_len > copy_len) {
    
		strcat(preview_buf, "...");
  }

  appendToBuffer(
    buffer, max_size, offset,
    "%s[\"#%03d\",\"", is_first ? "" : ",", slot_id);
  appendEscapedJsonString(
    buffer, max_size, offset, message.pushover_message_name);
  appendToBuffer(buffer, max_size, offset, "\",\"");
  appendEscapedJsonString(buffer, max_size, offset, preview_buf);
  appendToBuffer(buffer, max_size, offset, "\"]");
}

/*****************************************************************************/

void buildPushoverMessagesTableJsonPayload(
  uint16_t ui_label_id, int target_message_index) {

  if (ui_label_id == 0xFFFF) return;

  Z2S_LOCAL_BUF(char, json_payload, 4096, 1024);
  const size_t MAX_JSON_SIZE = sizeof(json_payload);

  size_t offset = 0;

  int total_messages = Z2S_getPushoverMessagesNumber();

  if (total_messages == 0) {
    current_message_id = -1;
    current_message_counter = -1;
    int len = snprintf(
      json_payload, MAX_JSON_SIZE,
      "{\"type\":\"update_action_table\",\"is_po\":true,\"target\":\"id%d\","
      "\"s\":-1,\"append\":false,\"start_idx\":0,\"d\":[]}",
      ui_label_id);
    if (len > 0) {
			sendWsTextAllThrottled(json_payload, len);
    }
    return;
  }

  int16_t next_slot = Z2S_findNextPushoverMessagePosition(0);
  Z2S_LOCAL_STRUCT(z2s_pushover_message_t, message);
  bool is_first_in_batch = true;

  for (int i = 0; i < total_messages; i++) {
    if (is_first_in_batch) {
      offset = 0;
      bool is_appending = (i > 0);
      appendToBuffer(
        json_payload, MAX_JSON_SIZE, offset,
        "{\"type\":\"update_action_table\",\"is_po\":true,\"target\":\"id%d\","
        "\"s\":%d,\"append\":%s,\"start_idx\":%d,\"d\":[",
        ui_label_id, target_message_index, is_appending ? "true" : "false", i);
    }

    Z2S_loadPushoverMessage(next_slot, message);

    addPushoverMessagesTableJsonRow(
      json_payload, MAX_JSON_SIZE, offset, next_slot, message,
      is_first_in_batch);
    is_first_in_batch = false;

    next_slot = Z2S_findNextPushoverMessagePosition(next_slot + 1);

    // Each Pushover row is at most ~250 bytes (120B preview + 32B name + escaping)
    if (((MAX_JSON_SIZE - offset) < 320) || (i == total_messages - 1)) {
      appendToBuffer(json_payload, MAX_JSON_SIZE, offset, "]}");
			sendWsTextAllThrottled(json_payload, offset);
      is_first_in_batch = true;
    }
  }
}

/*****************************************************************************/

void sendPushoverMessageRowEdit(uint16_t ui_label_id, int target_row_index) {

  if (ui_label_id == 0xFFFF) return;

  char json_payload[512] = {};
  size_t offset = 0;

  appendToBuffer(
    json_payload, sizeof(json_payload), offset,
    "{\"type\":\"edit_action_row\",\"target\":\"id%d\",\"idx\":%d,\"d\":",
    ui_label_id, target_row_index);

  z2s_pushover_message_t message = {};
  Z2S_loadPushoverMessage(current_message_id, message);

  addPushoverMessagesTableJsonRow(
    json_payload, sizeof(json_payload), offset, current_message_id, message,
    true);

  appendToBuffer(json_payload, sizeof(json_payload), offset, "}");
  sendWsTextAllThrottled(json_payload, strlen(json_payload));
}

/*****************************************************************************/

void enablePushoverTable(bool enable) {

  if (pushover_messages_table_label == 0xFFFF) return;

  char json_payload[256];
  snprintf(
    json_payload, sizeof(json_payload),
    "{\"type\":\"EXEC_JS\",\"code\":\" setTableDisabled('id%u', %s); \"}",
    pushover_messages_table_label, enable ? "false" : "true");
  sendWsTextAllThrottled(json_payload, strlen(json_payload));
}

/*****************************************************************************/

void enablePushoverMessageDetails(bool enable) {

  if (!enable) {
    ESPUI.updateText(pushover_message_name_text, empty_str);
    ESPUI.updateText(pushover_message_text_text, working_str);
  }
  enableControlStyle(pushover_message_details_label, enable);
  enableControlStyle(pushover_message_name_text, enable);
  enableControlStyle(pushover_message_text_text, enable);
}

/*****************************************************************************/

void updatePushoverMessageButtons() {

  bool has_selected_msg = (current_message_id >= 0);
  bool is_viewing =
    (current_pushover_message_gui_state == VIEW_PUSHOVER_MESSAGE);

  enableControlStyle(pushover_message_new_button, is_viewing);
  enableControlStyle(
    pushover_message_edit_button, is_viewing && has_selected_msg);
  enableControlStyle(
    pushover_message_copy_button, is_viewing && has_selected_msg);
  enableControlStyle(
    pushover_message_remove_button, is_viewing && has_selected_msg);

  enableControlStyle(pushover_message_save_button, !is_viewing);
  enableControlStyle(pushover_message_cancel_button, !is_viewing);
}

/*****************************************************************************/

void updatePushoverMessageDetails(
  z2s_pushover_message_t &message, bool empty_message = false) {

  if (current_pushover_message_gui_state == VIEW_PUSHOVER_MESSAGE) {
    if (previous_pushover_message_gui_state != VIEW_PUSHOVER_MESSAGE)
      enablePushoverMessageDetails(false);
    return;
  }

  ESPUI.updateText(pushover_message_name_text, empty_message ? empty_str : message.pushover_message_name);

  ESPUI.updateText(pushover_message_text_text, empty_message ? empty_str : message.pushover_message_text);
}

/*****************************************************************************/

bool fillPushoverMessageDetails(z2s_pushover_message_t &message) {

  const char *name_str =
    ESPUI.getControl(pushover_message_name_text)->getValueCstr();
  const char *text_str =
    ESPUI.getControl(pushover_message_text_text)->getValueCstr();

  if (!name_str || strlen(name_str) == 0 || !text_str || strlen(text_str) == 0)
    return false;

  size_t name_size = mbstrnlen(name_str, PUSHOVER_MESSAGE_NAME_MAX_SIZE - 1);
  strncpy(message.pushover_message_name, name_str, name_size);
  message.pushover_message_name[name_size] = '\0';

  size_t text_size = mbstrnlen(text_str, PUSHOVER_MESSAGE_TEXT_MAX_SIZE - 1);
  strncpy(message.pushover_message_text, text_str, text_size);
  message.pushover_message_text[text_size] = '\0';

  return true;
}

/*****************************************************************************/

void buildPushoverTabGUI() {

  int16_t first_message = Z2S_findNextPushoverMessagePosition(0);
  if (first_message >= 0) {
    current_message_id = first_message;
    current_message_counter = Z2S_getPushoverMessageCounter(first_message);
  }

  auto pushover_tab = ESPUI.addControl(
    Control::Type::Tab, empty_str, "Pushover",
    Control::Color::Dark, Control::noParent);

  // Panel 1: Pushover API Credentials
  auto pushover_credentials_label = ESPUI.addControl(
    Control::Type::Label, "Pushover credentials", empty_str,
    Control::Color::Dark, pushover_tab);
  ESPUI.setElementStyle(pushover_credentials_label, clearLabelStyle);

  pushover_api_token_text = ESPUI.addControl(
    Control::Type::Text, "Application API token (30 characters)", empty_str,
    Control::Color::Dark, pushover_credentials_label, generalCallback);
  //ESPUI.getControl(pushover_api_token_text)->reserve(31);
  ESPUI.setElementStyle(
    pushover_api_token_text,
    "width: calc(40% - 10px); min-width: 220px; margin: 0 5px 10px 5px;");

  pushover_user_token_text = ESPUI.addControl(
    Control::Type::Text, "User key (30 characters)", empty_str,
    Control::Color::Dark, pushover_credentials_label, generalCallback);
  //ESPUI.getControl(pushover_user_token_text)->reserve(31);
  ESPUI.setElementStyle(
    pushover_user_token_text,
    "width: calc(40% - 10px); min-width: 220px; margin: 0 5px 10px 5px;");

  auto pushover_save_data_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "Save",
    Control::Color::Dark, pushover_credentials_label, pushoverMessagesCallback,
    (void *)GUI_CB_PUSHOVER_SAVE_DATA_FLAG);
  ESPUI.setElementStyle(
    pushover_save_data_button,
    "width: calc(20% - 10px); min-width: 80px; margin: 0 5px 10px 5px;");

  ESPUI.setPanelWide(pushover_credentials_label, true);

  char token_buf[31] = {};
  Z2S_GatewayPreferences.getString(
    "PUSHOVER_API", token_buf, sizeof(token_buf));
  ESPUI.updateText(pushover_api_token_text, token_buf);

  memset(token_buf, 0, sizeof(token_buf));
  Z2S_GatewayPreferences.getString(
    "PUSHOVER_USER", token_buf, sizeof(token_buf));
  ESPUI.updateText(pushover_user_token_text, token_buf);

  // Panel 2: Pushover Messages Table
  pushover_messages_table_label = ESPUI.addControl(
    Control::Type::Label, "Pushover messages table", empty_str,
    Control::Color::Dark, pushover_tab);
  ESPUI.setPanelWide(pushover_messages_table_label, true);

  // Panel 3: Pushover Management Buttons
  pushover_message_new_button = ESPUI.addControl(
    Control::Type::Button, "Pushover messages management", "NEW MESSAGE",
    Control::Color::Dark, pushover_tab, pushoverMessagesCallback,
    (void *)GUI_CB_PUSHOVER_MESSAGE_NEW_FLAG);

  pushover_message_edit_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "EDIT MESSAGE",
    Control::Color::Dark, pushover_message_new_button, pushoverMessagesCallback,
    (void *)GUI_CB_PUSHOVER_MESSAGE_EDIT_FLAG);

  pushover_message_copy_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "COPY MESSAGE",
    Control::Color::Dark, pushover_message_new_button, pushoverMessagesCallback,
    (void *)GUI_CB_PUSHOVER_MESSAGE_COPY_FLAG);

  pushover_message_save_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "SAVE MESSAGE",
    Control::Color::Dark, pushover_message_new_button, pushoverMessagesCallback,
    (void *)GUI_CB_PUSHOVER_MESSAGE_SAVE_FLAG);

  pushover_message_cancel_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "CANCEL CHANGES",
    Control::Color::Dark, pushover_message_new_button, pushoverMessagesCallback,
    (void *)GUI_CB_PUSHOVER_MESSAGE_CANCEL_FLAG);

  pushover_message_remove_button = ESPUI.addControl(
    Control::Type::Button, empty_str, "DELETE MESSAGE",
    Control::Color::Alizarin, pushover_message_new_button,
    pushoverMessagesCallback, (void *)GUI_CB_PUSHOVER_MESSAGE_REMOVE_FLAG);

  pushover_message_state_label = ESPUI.addControl(
    Control::Type::Label, empty_str, three_dots_str,
    Control::Color::Dark, pushover_message_new_button);

  ESPUI.setPanelWide(pushover_message_new_button, true);

  // Panel 4: Pushover Message Details Editor
  pushover_message_details_label = ESPUI.addControl(
    Control::Type::Label, "Pushover message details", empty_str,
    Control::Color::Dark, pushover_tab);
  ESPUI.setElementStyle(pushover_message_details_label, clearLabelStyle);

  pushover_message_name_text = ESPUI.addControl(
    Control::Type::Text, "Message name (max 32 characters)", empty_str,
    Control::Color::Dark, pushover_message_details_label, generalCallback);
  //ESPUI.getControl(pushover_message_name_text)->reserve(
  //  PUSHOVER_MESSAGE_NAME_MAX_SIZE);
  ESPUI.setElementStyle(
    pushover_message_name_text,
    "width: calc(30% - 10px); min-width: 200px; margin: 0 5px 10px 5px;");

  pushover_message_text_text = ESPUI.addControl(
    Control::Type::Text, "Message text (max 1023 characters)", empty_str,
    Control::Color::Dark, pushover_message_details_label, generalCallback);
  //ESPUI.getControl(pushover_message_text_text)->reserve(
  //  PUSHOVER_MESSAGE_TEXT_MAX_SIZE);

  BasicControl *po_textarea = ESPUI.getControl(pushover_message_text_text);
  po_textarea->control_flags |= CONTROL_FLAG_TEXTAREA;
  po_textarea->rows = 4;
  po_textarea->cols = 64;

  ESPUI.setElementStyle(
    pushover_message_text_text,
    "resize: none; width: calc(70% - 10px); min-width: 260px; "
    "margin: 0 5px 10px 5px;");

  pushover_message_help_label = ESPUI.addControl(
    Control::Type::Label, empty_str,
    "Extra Pushover fields follow the text as &amp;key=value, e.g. "
    "<i>Door opened&amp;title=Alarm&amp;sound=siren&amp;priority=1</i><br>"
    "Keys: title, sound, priority (-2..2), url, url_title, device, html, "
    "monospace, ttl. priority=2 also needs &amp;retry=60&amp;expire=3600.<br>"
    "Values: {12} channel 12, {12.humi} field, {12.voltage.2} phase 2, "
    "{12|1} 1 decimal, {time}, {date}.<br>"
    "The same message is sent at most once per 10 s; the total is limited "
    "to 1023 characters.",
    Control::Color::Dark, pushover_message_details_label);
  ESPUI.setElementStyle(pushover_message_help_label, clearLabelStyle);

  ESPUI.setPanelWide(pushover_message_details_label, true);

  enablePushoverMessageDetails(false);
  updatePushoverMessageButtons();
}

/*****************************************************************************/

void pushoverMessagesCallback(BasicControl *sender, int type, void *param) {

  if (type == B_UP) {
    addGUICommand(gui_cmd_pushover_message_callback, (int32_t)param);
  }
}

/*****************************************************************************/

void pushoverMessagesCallbackMain(int32_t flag) {

  z2s_pushover_message_t new_message = {};

  switch ((uint32_t)flag) {


    case GUI_CB_PUSHOVER_SAVE_DATA_FLAG: {

      Z2S_GatewayPreferences.putString(
        "PUSHOVER_API",
        ESPUI.getControl(pushover_api_token_text)->getValueCstr());
      Z2S_GatewayPreferences.putString(
        "PUSHOVER_USER",
        ESPUI.getControl(pushover_user_token_text)->getValueCstr());

      ESPUI.updateLabel(
        pushover_message_state_label,
        "Pushover API token and User key saved!");
    } break;


    case GUI_CB_PUSHOVER_MESSAGE_NEW_FLAG: {

      if (current_pushover_message_gui_state != VIEW_PUSHOVER_MESSAGE)
        return;

      new_message_id = Z2S_findFreePushoverMessageIndex();
      if (new_message_id == -1) {
        ESPUI.updateLabel(
          pushover_message_state_label,
          "Pushover messages table is full - can't add new message!");
        return;
      }

      previous_pushover_message_gui_state = current_pushover_message_gui_state;
      current_pushover_message_gui_state = NEW_PUSHOVER_MESSAGE;
      enablePushoverMessageDetails(true);
      updatePushoverMessageDetails(new_message, true);
      updatePushoverMessageButtons();
      enablePushoverTable(false);
      ESPUI.updateLabel(
        pushover_message_state_label,
        "Enter message name and text, then click SAVE MESSAGE.");
    } break;


    case GUI_CB_PUSHOVER_MESSAGE_EDIT_FLAG: {

      if ((current_pushover_message_gui_state != VIEW_PUSHOVER_MESSAGE) ||
          (current_message_id == -1))
        return;

      previous_pushover_message_gui_state = current_pushover_message_gui_state;
      current_pushover_message_gui_state = EDIT_PUSHOVER_MESSAGE;
      Z2S_loadPushoverMessage(current_message_id, new_message);
      enablePushoverMessageDetails(true);
      updatePushoverMessageDetails(new_message, false);
      updatePushoverMessageButtons();
      enablePushoverTable(false);
      ESPUI.updateLabel(
        pushover_message_state_label,
        "Edit message details and click SAVE MESSAGE.");
    } break;


    case GUI_CB_PUSHOVER_MESSAGE_COPY_FLAG: {

      if ((current_pushover_message_gui_state != VIEW_PUSHOVER_MESSAGE) ||
          (current_message_id == -1))
        return;

      new_message_id = Z2S_findFreePushoverMessageIndex();
      if (new_message_id == -1) {
        ESPUI.updateLabel(
          pushover_message_state_label,
          "Pushover messages table is full - can't copy message!");
        return;
      }

      previous_pushover_message_gui_state = current_pushover_message_gui_state;
      current_pushover_message_gui_state = COPY_PUSHOVER_MESSAGE;
      Z2S_loadPushoverMessage(current_message_id, new_message);
      enablePushoverMessageDetails(true);
      updatePushoverMessageDetails(new_message, false);
      updatePushoverMessageButtons();
      enablePushoverTable(false);
      ESPUI.updateLabel(
        pushover_message_state_label,
        "Modify copied message and click SAVE MESSAGE.");
    } break;


    case GUI_CB_PUSHOVER_MESSAGE_SAVE_FLAG: {

      if ((current_pushover_message_gui_state != NEW_PUSHOVER_MESSAGE) &&
          (current_pushover_message_gui_state != EDIT_PUSHOVER_MESSAGE) &&
          (current_pushover_message_gui_state != COPY_PUSHOVER_MESSAGE))
        return;

      if (!fillPushoverMessageDetails(new_message)) {
        ESPUI.updateLabel(
          pushover_message_state_label,
          "Required message name or text is missing!");
        return;
      }

      bool is_edit =
        (current_pushover_message_gui_state == EDIT_PUSHOVER_MESSAGE);

      if (!is_edit) {
        current_message_id = new_message_id;
      }

      new_message.pushover_message_subaction_id = current_message_id;

      bool save_result =
        Z2S_savePushoverMessage(current_message_id, new_message);
      current_message_counter =
        Z2S_getPushoverMessageCounter(current_message_id);

      previous_pushover_message_gui_state = SAVE_PUSHOVER_MESSAGE;
      current_pushover_message_gui_state = VIEW_PUSHOVER_MESSAGE;

      enablePushoverMessageDetails(false);
      updatePushoverMessageButtons();

      if (is_edit) {
        sendPushoverMessageRowEdit(
          pushover_messages_table_label, current_message_counter - 1);
      } else {
        buildPushoverMessagesTableJsonPayload(
          pushover_messages_table_label, current_message_counter - 1);
      }
      enablePushoverTable(true);

      ESPUI.updateLabel(
        pushover_message_state_label,
        save_result ? "Saving Pushover message: SUCCESS!"
                    : "Saving Pushover message: FAILED!");
    } break;


    case GUI_CB_PUSHOVER_MESSAGE_CANCEL_FLAG: {

      if ((current_pushover_message_gui_state != NEW_PUSHOVER_MESSAGE) &&
          (current_pushover_message_gui_state != EDIT_PUSHOVER_MESSAGE) &&
          (current_pushover_message_gui_state != COPY_PUSHOVER_MESSAGE))
        return;

      previous_pushover_message_gui_state = CANCEL_PUSHOVER_MESSAGE;
      current_pushover_message_gui_state = VIEW_PUSHOVER_MESSAGE;
      enablePushoverMessageDetails(false);
      updatePushoverMessageButtons();
      enablePushoverTable(true);
      ESPUI.updateLabel(pushover_message_state_label, "Changes cancelled!");
    } break;


    case GUI_CB_PUSHOVER_MESSAGE_REMOVE_FLAG: {

      if ((current_pushover_message_gui_state != VIEW_PUSHOVER_MESSAGE) ||
          (current_message_id == -1))
        return;

      previous_pushover_message_gui_state = REMOVE_PUSHOVER_MESSAGE;
      bool remove_result = Z2S_removePushoverMessage(current_message_id);

      int16_t next_msg = Z2S_findNextPushoverMessagePosition(0);
      if (next_msg >= 0) {
        current_message_id = next_msg;
        current_message_counter = Z2S_getPushoverMessageCounter(next_msg);
      } else {
        current_message_id = -1;
        current_message_counter = -1;
      }

      current_pushover_message_gui_state = VIEW_PUSHOVER_MESSAGE;
      enablePushoverMessageDetails(false);
      updatePushoverMessageButtons();

      buildPushoverMessagesTableJsonPayload(
        pushover_messages_table_label,
        (current_message_counter > 0) ? (current_message_counter - 1) : 0);
      enablePushoverTable(true);

      ESPUI.updateLabel(
        pushover_message_state_label,
        remove_result ? "Removing Pushover message: SUCCESS!"
                      : "Removing Pushover message: FAILED!");
    } break;
  }
}

/*****************************************************************************/

#endif  //USE_SUPLA_WEB_SERVER
