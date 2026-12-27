#ifndef WEB_GUI_TEMPLATES_H_
#define WEB_GUI_TEMPLATES_H_

#include "TuyaDatapoints.h"
#include "Z2S_custom_actions_events.h"


enum ActionGUIState : uint8_t {
	VIEW_ACTION,
	NEW_ACTION,
	EDIT_ACTION,
	SAVE_ACTION,
	CANCEL_ACTION,
	REMOVE_ACTION,
	COPY_ACTION
};

enum PushoverMessageGUIState : uint8_t {
	VIEW_PUSHOVER_MESSAGE,
	NEW_PUSHOVER_MESSAGE,
	EDIT_PUSHOVER_MESSAGE,
	SAVE_PUSHOVER_MESSAGE,
	CANCEL_PUSHOVER_MESSAGE,
	REMOVE_PUSHOVER_MESSAGE,
	COPY_PUSHOVER_MESSAGE
};

enum IrCodeGUIState : uint8_t {
	VIEW_IR_CODE,
	NEW_IR_CODE,
	EDIT_IR_CODE,
	SAVE_IR_CODE,
	CANCEL_IR_CODE,
	REMOVE_IR_CODE,
	COPY_IR_CODE
};

typedef struct __attribute__((packed)) zigbee_cluster_s {
	const char* zigbee_cluster_name;
	uint16_t zigbee_cluster_id;
} zigbee_cluster_t;

typedef struct __attribute__((packed)) zigbee_attribute_s {
	uint16_t zigbee_attribute_id;
	uint16_t zigbee_attribute_cluster_id;
	uint8_t zigbee_attribute_datatype_id;
	const char* zigbee_attribute_name;
} zigbee_attribute_t;

typedef struct __attribute__((packed)) zigbee_datatype_s {
	const char* zigbee_datatype_name;
	uint8_t zigbee_datatype_size;
	uint8_t zigbee_datatype_id;
} zigbee_datatype_t;

typedef struct zigbee_attribute_value_s {
	uint16_t zigbee_attribute_id;
	uint16_t zigbee_cluster_id;
	const char* zigbee_attribute_value_name;
	union {
		uint32_t zigbee_attribute_value;
		const char* zigbee_attribute_value_str;
	};
} zigbee_attribute_value_t;

typedef struct __attribute__((packed)) Tuya_datapoint_type_s {
	const char* Tuya_datapoint_type_name;
	uint8_t Tuya_datapoint_type_id;
	uint16_t Tuya_datapoint_type_length;
} Tuya_datapoint_type_t;

typedef struct __attribute__((packed)) Tuya_datapoint_desc_s {
	uint32_t    z2s_device_desc_id;
	uint8_t     Tuya_datapoint_id;
	uint8_t     Tuya_datapoint_type;
	const char* Tuya_datapoint_name;
	const char* Tuya_datapoint_description;
} Tuya_datapoint_desc_t;

typedef struct __attribute__((packed)) zigbee_manufacturer_code_s {
	uint16_t manufacturer_code;
	const char* manufacturer_name;
} zigbee_manufacturer_code_t;

typedef struct __attribute__((packed)) Supla_action_type_s {
	Supla::Action Supla_action_id;
	const char* Supla_action_name;
	uint16_t max_subactions_number;
} Supla_action_type_t;

typedef struct __attribute__((packed)) Supla_event_type_s {
	int16_t Supla_event_id; // All Supla events fit in int16_t
	bool is_condition;
	const char* Supla_event_name;
} Supla_event_type_t;

typedef struct __attribute__((packed)) Supla_condition_type_s {
	Supla::Conditions Supla_condition_id;
	const char* Supla_condition_name;
} Supla_condition_type_t;

inline constexpr const char* GUI_MODE_OPTIONS[] = {
	"No GUI on start",
	"Minimal GUI (Gateway + Credentials)",
	"Standard GUI (Minimal + Devices + Channels + Actions)",
	"Extended GUI (Standard + Clusters&Attributes)",
	"Full GUI",
	"Developer GUI (Gateway + C&A + AD + TCC)",
	"Supla GUI (Gateway + Credentials + Channels + Actions)",
	"Gateway + C&A",
	"Gateway + TCC",
	"Gateway + C&A + TCC",
	"Gateway + Devices + Channels",
	"Gateway + Zigbee + Devices + Channels + C&A + TCC",
	"Full GUI + AD",
	"Full GUI + SB",
	"Standard GUI + AD"
};

inline constexpr const char* GUI_BUILD_FLAGS_NAMES[] = {
	"Gateway",
	"WiFi & Supla credentials",
	"ZigBee settings",
	"ZigBee devices",
	"Supla channels",
	"Local actions",
	"Clusters & Attributes",
	"Advanced Devices",
	"Tuya custom cluster (0xEF00) devices",
	"SwitchBot channels",
	"Pushover",
	"IR remote devices"
};

inline constexpr zigbee_cluster_t zigbee_clusters[] PROGMEM = {

	{ .zigbee_cluster_name = "BASIC",										
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_BASIC },

	{ .zigbee_cluster_name = "POWER CONFIG",						
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG },

	{ .zigbee_cluster_name = "IDENTIFY",								
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IDENTIFY },

	{ .zigbee_cluster_name = "GROUPS",									
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_GROUPS },

	{ .zigbee_cluster_name = "SCENES",									
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_SCENES },

	{ .zigbee_cluster_name = "ON/OFF",									
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF },

	{ .zigbee_cluster_name = "ON/OFF SWITCH CONFIG",									
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG },

	{ .zigbee_cluster_name = "LEVEL CONTROL",						
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL },

	{ .zigbee_cluster_name = "ANALOG INPUT",				
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ANALOG_INPUT },

	{ .zigbee_cluster_name = "ANALOG OUTPUT",				
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT },
	
	{ .zigbee_cluster_name = "MULTISTATE INPUT",				
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_MULTI_INPUT },

	{ .zigbee_cluster_name = "MULTISTATE OUTPUT",				
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_MULTI_OUTPUT },

	{ .zigbee_cluster_name = "TIME",										
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TIME },

	{ .zigbee_cluster_name = "OTA UPGRADE",						
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OTA_UPGRADE },

	{ .zigbee_cluster_name = "POLL CONTROL",						
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POLL_CONTROL },

	{ .zigbee_cluster_name = "WINDOW COVERING",					
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING },

	{ .zigbee_cluster_name = "THERMOSTAT",							
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT },

	{ .zigbee_cluster_name = "THERMOSTAT UI",						
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT_UI_CONFIG },	

	{ .zigbee_cluster_name = "COLOR CONTROL",						
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL },			

	{ .zigbee_cluster_name = "ILLUMINANCE MEASUREMENT",	
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT },

	{ .zigbee_cluster_name = "TEMPERATURE MEASUREMENT",	
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT },

	{ .zigbee_cluster_name = "PRESSURE MEASUREMENT",		
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT },

	{ .zigbee_cluster_name = "FLOW MEASUREMENT",				
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_FLOW_MEASUREMENT },

	{ .zigbee_cluster_name = "HUMIDITY MEASUREMENT",		
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT },

	{ .zigbee_cluster_name = "OCCUPANCY SENSING",				
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING },

	{ .zigbee_cluster_name = "IAS ZONE",								
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE },

	{ .zigbee_cluster_name = "IAS WD",									
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_WD },

	{ .zigbee_cluster_name = "SIMPLE METERING",					
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_METERING },

	{ .zigbee_cluster_name = "ELECTRICAL MEASUREMENT",	
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT },
	
	{ .zigbee_cluster_name = "TUYA (0xE000)",						
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_0 },
	
	{ .zigbee_cluster_name = "TUYA (0xE001)",						
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1 },

	{ .zigbee_cluster_name = "ZOSUNG IR CONTROL (0xE004)",						
		.zigbee_cluster_id = ZOSUNG_IR_CONTROL_CUSTOM_CLUSTER },

	{ .zigbee_cluster_name = "ZOSUNG IR TRANSMIT (0xED00)",						
		.zigbee_cluster_id = ZOSUNG_IR_TRANSMIT_CUSTOM_CLUSTER },
	
	{ .zigbee_cluster_name = "TUYA (0xEF00)",						
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_EF00 },

  { .zigbee_cluster_name = "SHELLY RPC CLUSTER (0xFC01)",				
		.zigbee_cluster_id = SHELLY_CUSTOM_CLUSTER_ID_RPC },
	
	{ .zigbee_cluster_name = "DEVELCO (0xFC03)",				
		.zigbee_cluster_id = DEVELCO_CUSTOM_CLUSTER },

	{ .zigbee_cluster_name = "OSRAM / LEDVANCE (0xFC0F)",
		.zigbee_cluster_id = OSRAM_CUSTOM_CLUSTER },
	
	{ .zigbee_cluster_name = "SONOFF (0xFC11)",					
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER },

	{ .zigbee_cluster_name = "IKEA MOTION SENSOR (0xFC81)",
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR },
	
	{ .zigbee_cluster_name = "HEIMAN (0xFC90)",						
		.zigbee_cluster_id = HEIMAN_CUSTOM_CLUSTER },

	{ .zigbee_cluster_name = "LUMI (0xFCC0)",						
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER },

	{ .zigbee_cluster_name = "SLACKY DIY (0xFF65)",						
		.zigbee_cluster_id = SLACKY_DIY_CUSTOM_CLUSTER }
};

inline constexpr zigbee_datatype_t zigbee_datatypes[] PROGMEM = 

	{{ .zigbee_datatype_name = "NULL",			
		 .zigbee_datatype_size = 0x00,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL },

	 { .zigbee_datatype_name = "BOOL",			
	   .zigbee_datatype_size = 0x01,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL },

	 { .zigbee_datatype_name = "8BITMAP",	
	 	 .zigbee_datatype_size = 0x01,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP },

	 { .zigbee_datatype_name = "16BITMAP",	
	 	 .zigbee_datatype_size = 0x02,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_16BITMAP },

	 { .zigbee_datatype_name = "U8",				
	  .zigbee_datatype_size = 0x01,	
		.zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8 },
	 
	 { .zigbee_datatype_name = "U16",			
	   .zigbee_datatype_size = 0x02,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16 },

	 { .zigbee_datatype_name = "U24",			
	  .zigbee_datatype_size = 0x03,	
		.zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U24 },

	 { .zigbee_datatype_name = "U32",			
	  .zigbee_datatype_size = 0x04,	
		.zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32 },

   { .zigbee_datatype_name = "U48",			
	  .zigbee_datatype_size = 0x06,	
		.zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U48 },

	 { .zigbee_datatype_name = "S8",				
	   .zigbee_datatype_size = 0x01,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S8 },

	 { .zigbee_datatype_name = "S16",			
	   .zigbee_datatype_size = 0x02,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16 },

	 { .zigbee_datatype_name = "8ENUM",		
	   .zigbee_datatype_size = 0x01,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM },

	 { .zigbee_datatype_name = "16ENUM",		
	   .zigbee_datatype_size = 0x02,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_16BIT_ENUM },

	 { .zigbee_datatype_name = "SINGLE (FLOAT)",		
	   .zigbee_datatype_size = 0x04,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_SINGLE },

	 { .zigbee_datatype_name = "OSTRING",	
	   .zigbee_datatype_size = 0x00,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING },

	 { .zigbee_datatype_name = "CSTRING",	
	   .zigbee_datatype_size = 0x00,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING },

	 { .zigbee_datatype_name = "ARRAY",		
	   .zigbee_datatype_size = 0x00,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_ARRAY },

	 { .zigbee_datatype_name = "SET",			
	   .zigbee_datatype_size = 0x00,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_SET },

		{ .zigbee_datatype_name = "UTC TIME",			
	   .zigbee_datatype_size = 0x04,	
		 .zigbee_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_UTC_TIME }
	};

inline constexpr Tuya_datapoint_type_t Tuya_datapoint_types[] PROGMEM = 
	
	{{ .Tuya_datapoint_type_name = "RAW", 		
		 .Tuya_datapoint_type_id = TUYA_DP_TYPE_RAW, 
		 .Tuya_datapoint_type_length = 0x00 },
	
	 { .Tuya_datapoint_type_name = "BOOL", 	
	 	 .Tuya_datapoint_type_id = TUYA_DP_TYPE_BOOL, 
		 .Tuya_datapoint_type_length = 0x01 },

	 { .Tuya_datapoint_type_name = "VALUE", 	
	 	 .Tuya_datapoint_type_id = TUYA_DP_TYPE_VALUE, 
		 .Tuya_datapoint_type_length = 0x04 },

	 { .Tuya_datapoint_type_name = "STRING", 
	 	 .Tuya_datapoint_type_id = TUYA_DP_TYPE_STRING, 
		 .Tuya_datapoint_type_length = 0x00 },

	 { .Tuya_datapoint_type_name = "ENUM", 	
	 	 .Tuya_datapoint_type_id = TUYA_DP_TYPE_ENUM, 
		 .Tuya_datapoint_type_length = 0x01 },

	 { .Tuya_datapoint_type_name = "BITMAP", 
	 	 .Tuya_datapoint_type_id = TUYA_DP_TYPE_BITMAP, 
		 .Tuya_datapoint_type_length = 0x01 }
	};

inline constexpr zigbee_manufacturer_code_t zigbee_manufacturer_codes[] PROGMEM = {

	{ .manufacturer_code = PHILIPS_MANUFACTURER_CODE,	
		.manufacturer_name = "PHILIPS" },

	{ .manufacturer_code = LUMI_MANUFACTURER_CODE,		
	 	.manufacturer_name = "LUMI" },

	{ .manufacturer_code = DEVELCO_MANUFACTURER_CODE,	
	 	.manufacturer_name = "DEVELCO" },

	{ .manufacturer_code = SONOFF_MANUFACTURER_CODE,										
	 	.manufacturer_name = "SHENZHEN_COOLKIT_TECHNOLOGY_CO_LTD (SONOFF)" },

	{ .manufacturer_code = BOSCH_MANUFACTURER_CODE,										
	 	.manufacturer_name = "BOSCH" },

	{ .manufacturer_code = EUROTRONIC_MANUFACTURER_CODE,										
	 	.manufacturer_name = "EUROTRONIC" },

	{ .manufacturer_code = DANFOSS_MANUFACTURER_CODE,										
	 	.manufacturer_name = "DANFOSS" },

  { .manufacturer_code = SHELLY_MANUFACTURER_CODE,										
		.manufacturer_name = "SHELLY" },

	{ .manufacturer_code = HEIMAN_MANUFACTURER_CODE,										
		.manufacturer_name = "HEIMAN" },

	{ .manufacturer_code = SLACKY_DIY_MANUFACTURER_CODE,										
		.manufacturer_name = "SLACKY DIY" },
	
	{ .manufacturer_code = OSRAM_MANUFACTURER_CODE,
		.manufacturer_name = "OSRAM / LEDVANCE" },

	{ .manufacturer_code = IKEA_MANUFACTURER_CODE,
		.manufacturer_name = "IKEA OF SWEDEN" }
	};

inline constexpr Supla_action_type_t Supla_actions [] PROGMEM = {
	
	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TURN_ON,
		.Supla_action_name = "TURN ON" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TURN_OFF,
		.Supla_action_name = "TURN OFF" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TOGGLE,
		.Supla_action_name = "TOGGLE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_SET,
		.Supla_action_name = "SET" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_CLEAR,
		.Supla_action_name = "CLEAR" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_OPEN,
		.Supla_action_name = "OPEN" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_OPEN_WITH_TIMEOUT,
		.Supla_action_name = "OPEN WITH TIMEOUT"},

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_CLOSE,
		.Supla_action_name = "CLOSE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CLOSE_WITH_TIMEOUT,
		.Supla_action_name = "CLOSE WITH TIMEOUT"},

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_STOP,
		.Supla_action_name = "STOP" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_OPEN_OR_STOP,
		.Supla_action_name = "OPEN OR STOP" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_CLOSE_OR_STOP,
		.Supla_action_name = "CLOSE OR STOP" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_STEP_BY_STEP,
		.Supla_action_name = "STEP BY STEP" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_MOVE_UP,
		.Supla_action_name = "MOVE UP" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_MOVE_DOWN,
		.Supla_action_name = "MOVE DOWN" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_MOVE_UP_OR_STOP,
		.Supla_action_name = "MOVE UP OR STOP" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_MOVE_DOWN_OR_STOP,
		.Supla_action_name = "MOVE DOWN OR STOP" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TURN_ON_W,
		.Supla_action_name = "TURN ON DIMMER" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TURN_OFF_W,
		.Supla_action_name = "TURN OFF DIMMER" },
	
	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TURN_ON_RGB,
		.Supla_action_name = "TURN ON RGB" },	

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TURN_OFF_RGB,
		.Supla_action_name = "TURN OFF RGB" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_BRIGHTEN_ALL,
		.Supla_action_name = "BRIGHTEN ALL" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_BRIGHTEN_W,
		.Supla_action_name = "BRIGHTEN WHITE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_DIM_ALL,
		.Supla_action_name = "DIM ALL" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_DIM_W,
		.Supla_action_name = "DIM WHITE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_BRIGHTEN_RGB,
		.Supla_action_name = "BRIGHTEN RGB" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_DIM_RGB,
		.Supla_action_name = "DIM RGB" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_RESET,
		.Supla_action_name = "RESET COUNTER" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_INCREMENT,
		.Supla_action_name = "INCREMENT COUNTER" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_DECREMENT,
		.Supla_action_name = "DECREMENT COUNTER" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_ENTER_CONFIG_MODE,
		.Supla_action_name = "ENTER CONFIG MODE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_SOFT_RESTART,
		.Supla_action_name = "SOFT RESTART" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_INCREASE_TEMPERATURE,
		.Supla_action_name = "INCREASE TEMPERATURE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_DECREASE_TEMPERATURE,
		.Supla_action_name = "DECREASE TEMPERATURE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TOGGLE_MANUAL_WEEKLY_SCHEDULE_MODES,
		.Supla_action_name = "TOGGLE_MANUAL_WEEKLY_SCHEDULE_MODES" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_TOGGLE_OFF_MANUAL_WEEKLY_SCHEDULE_MODES,
		.Supla_action_name = "TOGGLE_OFF/MANUAL/WEEKLY SCHEDULE MODES" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_SWITCH_TO_MANUAL_MODE,
		.Supla_action_name = "SWITCH TO MANUAL MODE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CORE_ACTION_SWITCH_TO_WEEKLY_SCHEDULE_MODE,
		.Supla_action_name = "SWITCH TO WEEKLY SCHEDULE MODE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_ON_MAX_TEMPERATURE,
		.Supla_action_name = "TURN ON MAX TEMPERATURE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_ON_MIN_TEMPERATURE,
		.Supla_action_name = "TURN ON MIN TEMPERATURE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_ON_BACKLIGHT,
		.Supla_action_name = "TURN ON BACKLIGHT" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_OFF_BACKLIGHT,
		.Supla_action_name = "TURN_OFF BACKLIGHT" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_ON_CHILD_LOCK,
		.Supla_action_name = "TURN ON CHILD LOCK" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_OFF_CHILD_LOCK,
		.Supla_action_name = "TURN_OFF CHILD LOCK" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_RESEND_RELAY_STATE,
		.Supla_action_name = "RESEND RELAY STATE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_RELAY_STATE_DISABLED,
		.Supla_action_name = "DISABLE RELAY" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_RESYNC_REMOTE_RELAY,
		.Supla_action_name = "RESYNC REMOTE RELAY" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_COPY_ON_STATE,
		.Supla_action_name = "COPY ON STATE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_COPY_OFF_STATE,
		.Supla_action_name = "COPY OFF STATE" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_OFF_RELAY_5_SECONDS,
		.Supla_action_name = "TURN OFF RELAY FOR 5 SECONDS" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_OPEN_ZIGBEE_NETWORK,
		.Supla_action_name = "START ZIGBEE PAIRING" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CLOSE_ZIGBEE_NETWORK,
		.Supla_action_name = "CLOSE ZIGBEE PAIRING" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_FORCE_BIND_DEVICE,
		.Supla_action_name = "SET FORCE DEVICE TO BIND GATEWAY" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CLEAR_FORCE_BIND_DEVICE,
		.Supla_action_name = "CLEAR FORCE DEVICE TO BIND GATEWAY" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_START_GUI_MINIMAL,
		.Supla_action_name = "START GUI (MINIMAL)" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_START_GUI_STANDARD,
		.Supla_action_name = "START GUI (STANDARD)" },
	
	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_START_TIMER,
		.Supla_action_name = "START TIMER" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_STOP_TIMER,
		.Supla_action_name = "STOP TIMER" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_RAISE_USER_EVENT_FIRST_ACTION,
		.Supla_action_name = "RAISE USER EVENT (SUBACTION 0-7 = EVENT 1-8)",
		.max_subactions_number = 8 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_ON_LED_WHITE,
		.Supla_action_name = "TURN ON LED (WHITE)" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TURN_OFF_LED,
		.Supla_action_name = "TURN OFF LED" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_IAS_NOTIFICATIONS_ON,
		.Supla_action_name = "TURN ON GATEWAY SENSOR NOTIFICATIONS" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_IAS_NOTIFICATIONS_OFF,
		.Supla_action_name = "TURN OFF GATEWAY SENSOR NOTIFICATIONS" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_PUSHOVER_FIRST_ACTION,
		.Supla_action_name = "SEND PUSHOVER MESSAGE (USE SUBACTION 0-255)",
		.max_subactions_number = 256 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_PLAY_MELODY_FIRST_ACTION,
		.Supla_action_name = "PLAY MELODY (USE SUBACTION 0-31)",
		.max_subactions_number = 32 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_VOLUME_FIRST_ACTION,
		.Supla_action_name = "SET VOLUME (USE SUBACTION 0-255)",
		.max_subactions_number = 256 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_DURATION_FIRST_ACTION,
		.Supla_action_name = "SET DURATION (USE SUBACTION 0-255)",
		.max_subactions_number = 256 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_BRIGHTEN_W_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "BRIGHTEN WHITE WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 }, 

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DIM_W_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "DIM WHITE WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SWITCH_WHITE_RGB,
		.Supla_action_name = "SWITCH WHITE / RGB",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_RED,
		.Supla_action_name = "SET RED (CLEAR GREEN AND BLUE)",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_GREEN,
		.Supla_action_name = "SET GREEN (CLEAR RED AND BLUE)",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_BLUE,
		.Supla_action_name = "SET BLUE (CLEAR RED AND GREEN)",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_BRIGHTNESS_FIRST_ACTION,
		.Supla_action_name = "SET WHITE BRIGHTNESS (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_POSITION_FIRST_ACTION,
		.Supla_action_name = "SET SHUTTER POSITION (USE SUBACTION 0-100, "
		  "100 = CLOSED)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_WARMER_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "WARMER WHITE WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_COOLER_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "COOLER WHITE WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_COLOR_TEMPERATURE_FIRST_ACTION,
		.Supla_action_name = "SET COLOUR TEMPERATURE (USE SUBACTION 0-100, "
		  "0 = WARMEST, 100 = COOLEST)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_NEXT_COLOR_TEMPERATURE_PRESET,
		.Supla_action_name = "NEXT COLOUR TEMPERATURE (WARM / NEUTRAL / COOL)",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_BRIGHTEN_RGB_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "BRIGHTEN RGB WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DIM_RGB_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "DIM RGB WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_BRIGHTEN_ACTIVE_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "BRIGHTEN WHITE OR RGB WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DIM_ACTIVE_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "DIM WHITE OR RGB WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_HUE_UP_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "HUE UP WITH STEP (USE SUBACTION 0-180, DEGREES)",
		.max_subactions_number = 181 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_HUE_DOWN_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "HUE DOWN WITH STEP (USE SUBACTION 0-180, DEGREES)",
		.max_subactions_number = 181 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SATURATION_UP_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "SATURATION UP WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SATURATION_DOWN_WITH_STEP_FIRST_ACTION,
		.Supla_action_name = "SATURATION DOWN WITH STEP (USE SUBACTION 0-100)",
		.max_subactions_number = 101 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_ACTIVATE_NEXT_SCENE,
		.Supla_action_name = "ACTIVATE NEXT SCENE",
		.max_subactions_number = 0},

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_ACTIVATE_PREV_SCENE,
		.Supla_action_name = "ACTIVATE PREVIOUS SCENE",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_ACTIVATE_MUSIC_MODE_FIRST_ACTION,
		.Supla_action_name = "ACTIVATE MUSIC MODE (USE SUBACTION 0-5: ROCK, JAZZ, "
		  "CLASSIC, ROLLING, ENERGY, SPECTRUM)",
		.max_subactions_number = 6 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_ACTIVATE_NEXT_MUSIC_MODE,
		.Supla_action_name = "MUSIC MODE ON / NEXT PROGRAMME",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_ACTIVATE_PREV_MUSIC_MODE,
		.Supla_action_name = "MUSIC MODE ON / PREVIOUS PROGRAMME",
		.max_subactions_number = 0 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SEND_IR_CODE_FIRST_ACTION,
		.Supla_action_name = "SEND IR CODE (USE SUBACTION 0-255)",
		.max_subactions_number = 256 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_SET_LOGIC_GATE_PIN_FIRST_ACTION,
		.Supla_action_name = "SET LOGIC GATE PIN (USE SUBACTION 0-31)",
		.max_subactions_number = 32 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_CLEAR_LOGIC_GATE_PIN_FIRST_ACTION,
		.Supla_action_name = "CLEAR LOGIC GATE PIN (USE SUBACTION 0-31)",
		.max_subactions_number = 32 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_TOGGLE_LOGIC_GATE_PIN_FIRST_ACTION,
		.Supla_action_name = "TOGGLE LOGIC GATE PIN (USE SUBACTION 0-31)",
		.max_subactions_number = 32 },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMIN_VALUE_1,
    .Supla_action_name = "CGPM: INCREASE T_MIN (+0.1)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMIN_VALUE_1,
    .Supla_action_name = "CGPM: DECREASE T_MIN (-0.1)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMIN_VALUE_5,
    .Supla_action_name = "CGPM: INCREASE T_MIN (+0.5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMIN_VALUE_5,
    .Supla_action_name = "CGPM: DECREASE T_MIN (-0.5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMIN_VALUE_50,
    .Supla_action_name = "CGPM: INCREASE T_MIN (+5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMIN_VALUE_50,
    .Supla_action_name = "CGPM: DECREASE T_MIN (-5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMIN_VALUE_100,
    .Supla_action_name = "CGPM: INCREASE T_MIN (+10)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMIN_VALUE_100,
    .Supla_action_name = "CGPM: DECREASE T_MIN (-10)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMAX_VALUE_1,
    .Supla_action_name = "CGPM: INCREASE T_MAX (+0.1)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMAX_VALUE_1,
    .Supla_action_name = "CGPM: DECREASE T_MAX (-0.1)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMAX_VALUE_5,
    .Supla_action_name = "CGPM: INCREASE T_MAX (+0.5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMAX_VALUE_5,
    .Supla_action_name = "CGPM: DECREASE T_MAX (-0.5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMAX_VALUE_50,
    .Supla_action_name = "CGPM: INCREASE T_MAX (+5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMAX_VALUE_50,
    .Supla_action_name = "CGPM: DECREASE T_MAX (-5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_TMAX_VALUE_100,
    .Supla_action_name = "CGPM: INCREASE T_MAX (+10)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_TMAX_VALUE_100,
    .Supla_action_name = "CGPM: DECREASE T_MAX (-10)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_SETPOINT_VALUE_1,
    .Supla_action_name = "CGPM: INCREASE SETPOINT (+0.1)" },
		
  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_SETPOINT_VALUE_1,
    .Supla_action_name = "CGPM: DECREASE SETPOINT (-0.1)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_SETPOINT_VALUE_5,
    .Supla_action_name = "CGPM: INCREASE SETPOINT (+0.5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_SETPOINT_VALUE_5,
    .Supla_action_name = "CGPM: DECREASE SETPOINT (-0.5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_SETPOINT_VALUE_50,
    .Supla_action_name = "CGPM: INCREASE SETPOINT (+5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_SETPOINT_VALUE_50,
    .Supla_action_name = "CGPM: DECREASE SETPOINT (-5)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_SETPOINT_VALUE_100,
    .Supla_action_name = "CGPM: INCREASE SETPOINT (+10)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_SETPOINT_VALUE_100,
    .Supla_action_name = "CGPM: DECREASE SETPOINT (-10)" },

	{ .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_DUTY_MIN_VALUE_1,
    .Supla_action_name = "CGPM: INCREASE DUTY_MIN (+1%)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_DUTY_MIN_VALUE_1,
    .Supla_action_name = "CGPM: DECREASE DUTY_MIN (-1%)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_DUTY_MIN_VALUE_5,
    .Supla_action_name = "CGPM: INCREASE DUTY_MIN (+5%)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_DUTY_MIN_VALUE_5,
    .Supla_action_name = "CGPM: DECREASE DUTY_MIN (-5%)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_DUTY_MAX_VALUE_1,
    .Supla_action_name = "CGPM: INCREASE DUTY_MAX (+1%)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_DUTY_MAX_VALUE_1,
    .Supla_action_name = "CGPM: DECREASE DUTY_MAX (-1%)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_INC_DUTY_MAX_VALUE_5,
    .Supla_action_name = "CGPM: INCREASE DUTY_MAX (+5%)" },

  { .Supla_action_id = (Supla::Action)Z2S_SUPLA_ACTION_DEC_DUTY_MAX_VALUE_5,
    .Supla_action_name = "CGPM: DECREASE DUTY_MAX (-5%)" }
	
};

inline constexpr Supla_event_type_t Supla_events [] PROGMEM = {
		
	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_CHANGE,
		.Supla_event_name =  "ON CHANGE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_HOLD,
		.Supla_event_name =  "ON HOLD" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_CLICK_1,
		.Supla_event_name =  "ON CLICK 1" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_CLICK_2,
		.Supla_event_name =  "ON CLICK 2" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_CLICK_3,
		.Supla_event_name =  "ON CLICK 3" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_CLICK_4,
		.Supla_event_name =  "ON CLICK 4" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_CLICK_5,
		.Supla_event_name =  "ON CLICK 5" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_LONG_CLICK_1,
		.Supla_event_name =  "ON LONG CLICK 1" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_LONG_CLICK_2,
		.Supla_event_name =  "ON LONG CLICK 2" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_LONG_CLICK_3,
		.Supla_event_name =  "ON LONG CLICK 3" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_LONG_CLICK_4,
		.Supla_event_name =  "ON LONG CLICK 4" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_LONG_CLICK_5,
		.Supla_event_name =  "ON LONG CLICK 5" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_TURN_ON,
		.Supla_event_name =  "ON TURN ON" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_TURN_OFF,
		.Supla_event_name =  "ON TURN OFF" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_OPEN,
		.Supla_event_name =  "ON VALVE OPEN" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_CLOSE,
		.Supla_event_name =  "ON VALVE CLOSE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_HVAC_HEATING,
		.Supla_event_name =  "ON HVAC HEATING" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_HVAC_STANDBY,
		.Supla_event_name =  "ON HVAC STANDBY" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_HVAC_WEEKLY_SCHEDULE_ENABLED,
		.Supla_event_name =  "ON HVAC WEEKLY SCHEDULE ENABLED" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_HVAC_WEEKLY_SCHEDULE_DISABLED,
		.Supla_event_name =  "ON HVAC WEEKLY SCHEDULE DISABLED" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_HVAC_MODE_OFF,
		.Supla_event_name =  "ON HVAC MODE OFF" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_HVAC_MODE_HEAT,
		.Supla_event_name =  "ON HVAC MODE HEAT" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_CORE_EVENT_ON_DEVICE_STATUS_CHANGE,
		.Supla_event_name =  "ON DEVICE STATUS CHANGE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_SUPLA_INITIALIZED,
		.Supla_event_name =  "ON SUPLA INITIALIZED" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_SUPLA_REGISTERED_AND_READY,
		.Supla_event_name =  "ON SUPLA REGISTERED AND READY" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_SUPLA_CONNECTION_LOST,
		.Supla_event_name =  "ON SUPLA CONNECTION LOST" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_ZIGBEE_STARTED,
		.Supla_event_name =  "ON ZIGBEE STACK STARTED" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_ZIGBEE_OPEN_NETWORK,
		.Supla_event_name =  "ON ZIGBEE NETWORK OPEN" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_ZIGBEE_CLOSE_NETWORK,
		.Supla_event_name =  "ON ZIGBEE NETWORK CLOSE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_GUI_STARTED,
		.Supla_event_name =  "ON GUI STARTED" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_EVERY_5_SECONDS,
		.Supla_event_name =  "ON EVERY 5 SECONDS" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_EVERY_30_SECONDS,
		.Supla_event_name =  "ON EVERY 30 SECONDS" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_EVERY_60_SECONDS,
		.Supla_event_name =  "ON EVERY 60 SECONDS" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_EVERY_24_HOURS,
		.Supla_event_name =  "ON EVERY 24 HOURS" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_EVERY_MINUTE,
		.Supla_event_name =  "ON EVERY MINUTE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_EVERY_HOUR,
		.Supla_event_name =  "ON EVERY HOUR" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_MIDNIGHT,
		.Supla_event_name =  "ON MIDNIGHT" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_SUNRISE,
		.Supla_event_name =  "ON SUNRISE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_SUNSET,
		.Supla_event_name =  "ON SUNSET" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_TIME_SYNCED,
		.Supla_event_name =  "ON TIME SYNCED" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 0,
		.Supla_event_name =  "ON USER EVENT 1" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 1,
		.Supla_event_name =  "ON USER EVENT 2" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 2,
		.Supla_event_name =  "ON USER EVENT 3" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 3,
		.Supla_event_name =  "ON USER EVENT 4" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 4,
		.Supla_event_name =  "ON USER EVENT 5" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 5,
		.Supla_event_name =  "ON USER EVENT 6" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 6,
		.Supla_event_name =  "ON USER EVENT 7" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 7,
		.Supla_event_name =  "ON USER EVENT 8" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_COPY_ON_STATE,
		.Supla_event_name =  "ON COPY ON STATE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_COPY_OFF_STATE,
		.Supla_event_name =  "ON COPY OFF STATE" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_CHILD_LOCK_ON,
		.Supla_event_name =  "ON CHILD LOCK ON" },

	{ .Supla_event_id = Z2S_SUPLA_EVENT_ON_CHILD_LOCK_OFF,
		.Supla_event_name =  "ON CHILD LOCK OFF" },

	{ .Supla_event_id = Supla::ON_LESS,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON LESS" },

	{ .Supla_event_id = Supla::ON_LESS_EQ,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON LESS EQ" },

	{ .Supla_event_id = Supla::ON_GREATER,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON GREATER" },

	{ .Supla_event_id = Supla::ON_GREATER_EQ,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON GREATER EQ" },

	{ .Supla_event_id = Supla::ON_BETWEEN,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON BETWEEN" },

	{ .Supla_event_id = Supla::ON_BETWEEN_EQ,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON BETWEEN EQ" },

	{ .Supla_event_id = Supla::ON_EQUAL,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON EQUAL" },

	{ .Supla_event_id = Supla::ON_LESS_ALT,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON LESS (2ND VALUE)" },

	{ .Supla_event_id = Supla::ON_LESS_EQ_ALT,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON LESS EQ (2ND VALUE)" },

	{ .Supla_event_id = Supla::ON_GREATER_ALT,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON GREATER (2ND VALUE)" },

	{ .Supla_event_id = Supla::ON_GREATER_EQ_ALT,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON GREATER EQ (2ND VALUE)" },

	{ .Supla_event_id = Supla::ON_BETWEEN_ALT,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON BETWEEN (2ND VALUE)" },

	{ .Supla_event_id = Supla::ON_BETWEEN_EQ_ALT,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON BETWEEN EQ (2ND VALUE)" },

	{ .Supla_event_id = Supla::ON_EQUAL_ALT,
		.is_condition = true,
		.Supla_event_name =  "[CONDITION] ON EQUAL (2ND VALUE)" }
};

inline constexpr Supla_condition_type_t Supla_conditions [] PROGMEM = {
	
	{ .Supla_condition_id = Supla::ON_LESS,
		.Supla_condition_name =  "ON LESS" },

	{ .Supla_condition_id = Supla::ON_LESS_EQ,
		.Supla_condition_name =  "ON LESS EQ" },

	{ .Supla_condition_id = Supla::ON_GREATER,
		.Supla_condition_name =  "ON GREATER" },

	{ .Supla_condition_id = Supla::ON_GREATER_EQ,
		.Supla_condition_name =  "ON GREATER EQ" },

	{ .Supla_condition_id = Supla::ON_BETWEEN,
		.Supla_condition_name =  "ON BETWEEN" },

	{ .Supla_condition_id = Supla::ON_BETWEEN_EQ,
		.Supla_condition_name =  "ON BETWEEN EQ" },

	{ .Supla_condition_id = Supla::ON_EQUAL,
		.Supla_condition_name =  "ON EQUAL" },

	{ .Supla_condition_id = Supla::ON_LESS_ALT,
		.Supla_condition_name =  "ON LESS (2ND VALUE)" },

	{ .Supla_condition_id = Supla::ON_LESS_EQ_ALT,
		.Supla_condition_name =  "ON LESS EQ (2ND VALUE)" },

	{ .Supla_condition_id = Supla::ON_GREATER_ALT,
		.Supla_condition_name =  "ON GREATER (2ND VALUE)" },

	{ .Supla_condition_id = Supla::ON_GREATER_EQ_ALT,
		.Supla_condition_name =  "ON GREATER EQ (2ND VALUE)" },

	{ .Supla_condition_id = Supla::ON_BETWEEN_ALT,
		.Supla_condition_name =  "ON BETWEEN (2ND VALUE)" },

	{ .Supla_condition_id = Supla::ON_BETWEEN_EQ_ALT,
		.Supla_condition_name =  "ON BETWEEN EQ (2ND VALUE)" },

	{ .Supla_condition_id = Supla::ON_EQUAL_ALT,
		.Supla_condition_name =  "ON EQUAL (2ND VALUE)" }
};

inline constexpr zigbee_attribute_t zigbee_attributes[] PROGMEM = {

//POWER CONFIG
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID, 
		.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "BATTERY VOLTAGE"
	},

	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "BATTERY PERCENTAGE"
	},


  //ON OFF
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "ON/OFF STATE"
	},

	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ON_OFF_ON_TIME, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "ON TIME"
	},

	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ON_OFF_OFF_WAIT_TIME, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "OFF WAIT TIME"
	},

	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ON_OFF_START_UP_ON_OFF, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "STARTUP ON/OFF"
	},

	{
		.zigbee_attribute_id  = 0x8002, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TUYA STARTUP ON/OFF"
	},

	{
		.zigbee_attribute_id  = 0x8001, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TUYA INDICATOR STATUS"
	},
	{
		.zigbee_attribute_id  = 0x8000, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "TUYA CHILD LOCK"
	},
	{
		.zigbee_attribute_id  = 0x5000, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TUYA BACKLIGHT"
	},

	{
		.zigbee_attribute_id  = 0x0, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "OFF (CMD)"
	},

	{
		.zigbee_attribute_id  = 0x1, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "ON (CMD)"
	},

	{
		.zigbee_attribute_id  = 0x2, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "TOGGLE (CMD)"
	},
	//ON/OFF SWITCH CONFIG

	{
		.zigbee_attribute_id  = 0x0000, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "SWITCH TYPE"
	},
	{
		.zigbee_attribute_id  = 0x0010, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "SWITCH ACTIONS"
	},

  //LEVEL CONTROL
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_LEVEL_CONTROL_CURRENT_LEVEL_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "CURRENT LEVEL"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_CMD_LEVEL_CONTROL_MOVE_TO_LEVEL, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_SET,
		.zigbee_attribute_name = "MOVE TO LEVEL (CMD)"
	},

	//TIME
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_TIME_TIME_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TIME, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_UTC_TIME,
		.zigbee_attribute_name = "TIME"
	},
  //POLL CONTROL
	{
		.zigbee_attribute_id  = 0x0000, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POLL_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
		.zigbee_attribute_name = "CHECK-IN INTERVAL"
	},

	{
		.zigbee_attribute_id  = 0x0001, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POLL_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
		.zigbee_attribute_name = "LONG POLL INTERVAL"
	},

	{
		.zigbee_attribute_id  = 0x0002, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POLL_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "SHORT POLL INTERVAL"
	},

	{
		.zigbee_attribute_id  = 0x0003, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POLL_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "FAST POLL TIMEOUT"
	},


  //WINDOW COVERING
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_WINDOW_COVERING_CURRENT_POSITION_LIFT_PERCENTAGE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "LIFT CURRENT POSITION (%)"
	},

	{
		.zigbee_attribute_id  = 0xF000, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TUYA CURTAIN SWITCH"
	},

	{
		.zigbee_attribute_id  = 0xF001, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TUYA CALIBRATION MODE"
	},

	{
		.zigbee_attribute_id  = 0xF002, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TUYA MOTOR"
	},

	{
		.zigbee_attribute_id  = 0xF003, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "TUYA CALIBRATION TIME (S)"
	},

	{
		.zigbee_attribute_id  = 0x00, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "OPEN (CMD)"
	},

	{
		.zigbee_attribute_id  = 0x01, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "CLOSE (CMD)"
	},

	{
		.zigbee_attribute_id  = 0x02, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "STOP (CMD)"
	},

	{
		.zigbee_attribute_id  = 0x03, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "CONTINUE (CMD)"
	},

	{
		.zigbee_attribute_id  = 0x05, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "MOVE TO POSITION (%)"
	},


  //THERMOSTAT
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "LOCAL TEMPERATURE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_CALIBRATION_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S8,
		.zigbee_attribute_name = "TEMPERATURE CALIBRATION"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_THERMOSTAT_OCCUPIED_HEATING_SETPOINT_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "HEATING SETPOINT"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_THERMOSTAT_SYSTEM_MODE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "SYSTEM MODE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_THERMOSTAT_RUNNING_MODE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "RUNNING MODE"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_THERMOSTAT_THERMOSTAT_RUNNING_STATE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_16BITMAP,
		.zigbee_attribute_name = "RUNNING STATE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_THERMOSTAT_UI_CONFIG_TEMPERATURE_DISPLAY_MODE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT_UI_CONFIG, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TEMPERATURE UNITS"
	},
	{
		.zigbee_attribute_id  = 0x0107, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT_UI_CONFIG, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "MEASUREMENT INTERVAL(3-30 S)"
	},
  //COLOR CONTROL
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_HUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "CURRENT HUE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_SATURATION_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "CURRENT SATURATION"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_X_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "CURRENT X"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_Y_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "CURRENT Y"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMPERATURE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "CURRENT COLOR TEMPERATURE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_COLOR_CONTROL_COLOR_MODE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "COLOR MODE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_COLOR_CONTROL_OPTIONS_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
		.zigbee_attribute_name = "COLOR OPTIONS"
	},
  //ILLUINANCE/TEMPERATURE/PRESSURE/FLOW/HUMIDITY
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MEASURED_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "ILLUMINANCE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MIN_MEASURED_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "MIN VALUE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MAX_MEASURED_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "MAX VALUE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "TEMPERATURE [°C/x100]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_MIN_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "MIN VALUE [°C/x100]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_MAX_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "MAX VALUE [°C/x100]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "PRESSURE [kPa/x10]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_MIN_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "MIN VALUE [kPa/x10]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_MAX_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "MAX VALUE [kPa/x10]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_FLOW_MEASUREMENT_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_FLOW_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "FLOW [m³/h/x10]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_FLOW_MEASUREMENT_MIN_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_FLOW_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "MIN VALUE [m³/h/x10]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_FLOW_MEASUREMENT_MAX_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_FLOW_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "MAX VALUE [m³/h/x10]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "HUMIDITY [%/x100]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MIN_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "MIN VALUE [%/x100]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MAX_VALUE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "MAX VALUE [%/x100]"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_OCCUPANCY_SENSING_OCCUPANCY_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
		.zigbee_attribute_name = "OCCUPANCY"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_OCCUPANCY_SENSING_OCCUPANCY_SENSOR_TYPE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "SENSOR TYPE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_OCCUPANCY_SENSING_OCCUPANCY_SENSOR_TYPE_BITMAP_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
		.zigbee_attribute_name = "SENSOR TYPE BITMAP"
	},
	{
		.zigbee_attribute_id  = 0x0010, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "SNZB-06P24 OCCUPANCY TIMEOUT (15-65535 [s])"
	},
	{
		.zigbee_attribute_id  = 0x0020, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "SNZB-03P/06P/TP-WGZBA MOTION TIMEOUT (03P: 5-60, 06P: 15-65535, TP: 10-3600 [s])"
	},
	{
		.zigbee_attribute_id  = 0x0022, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SNZB-06P OCCUPANCY SENSITIVITY (1[L]-3[H])"
	},
  //IAS ZONE
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_IAS_ZONE_ZONESTATE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "ZONE STATE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_IAS_ZONE_ZONETYPE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_16BIT_ENUM,
		.zigbee_attribute_name = "ZONE TYPE"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_IAS_ZONE_ZONESTATUS_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_16BITMAP,
		.zigbee_attribute_name = "ZONE STATUS"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_IAS_ZONE_ZONEID_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "ZONE ID"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_IAS_ZONE_NUMBER_OF_ZONE_SENSITIVITY_LEVELS_SUPPORTED_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SENSITIVITY LEVELS"
	},
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_IAS_ZONE_CURRENT_ZONE_SENSITIVITY_LEVEL_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SENSITIVITY LEVEL"
	},
	{
		.zigbee_attribute_id  = 0xF001, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TUYA KEEP TIME (0: 30, 1: 60, 2: 120)"
	},
  //IAS WD
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_IAS_WD_MAX_DURATION_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_WD, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "MAX DURATION"
	},
	{
		.zigbee_attribute_id  = 0x0001, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_WD, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "TUYA SIREN ALARM LIGHT"
	},
	{
		.zigbee_attribute_id  = 0x0002, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_WD, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "TUYA SIREN ALARM RADIO"
	},
	{
		.zigbee_attribute_id  = 0xF000, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_IAS_WD, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "PROMPT"
	},
  //METERING
  {
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_METERING_CURRENT_SUMMATION_DELIVERED_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_METERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U48,
		.zigbee_attribute_name = "CURRENT SUMMATION [kWh]"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_METERING_UNIT_OF_MEASURE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_METERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "UNIT OF MEASURE"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_METERING_MULTIPLIER_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_METERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U24,
		.zigbee_attribute_name = "MULTIPLIER"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_METERING_DIVISOR_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_METERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U24,
		.zigbee_attribute_name = "DIVISOR"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_METERING_SUMMATION_FORMATTING_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_METERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
		.zigbee_attribute_name = "FORMATTING"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_METERING_METERING_DEVICE_TYPE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_METERING, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
		.zigbee_attribute_name = "DEVICE TYPE"
	},
  //ELECTRICAL MESUREMENT
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_AC_FREQUENCY_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "AC FREQUENCY [Hz]"
	},
	{
		.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSVOLTAGE_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "RMS VOLTAGE [V]"
	},
	{	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSCURRENT_ID, 
	  .zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "RMS CURRENT [A]"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACTIVE_POWER_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "ACTIVE POWER [W]"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_REACTIVE_POWER_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "REACTIVE POWER [W]"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_APPARENT_POWER_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "APPARENT POWER [W]"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_POWER_FACTOR_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S8,
	.zigbee_attribute_name = "POWER FACTOR"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACVOLTAGE_MULTIPLIER_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "AC VOLTAGE MULTIPLIER"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACVOLTAGE_DIVISOR_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "AC VOLTAGE DIVISOR"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACCURRENT_MULTIPLIER_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "AC CURRENT MULTIPLIER"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACCURRENT_DIVISOR_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "AC CURRENT DIVISOR"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACPOWER_MULTIPLIER_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "AC POWER MULTIPLIER"
	},
	{
	.zigbee_attribute_id  = ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACPOWER_DIVISOR_ID, 
	.zigbee_attribute_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ELECTRICAL_MEASUREMENT, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "AC POWER DIVISOR"
	},
	{
	.zigbee_attribute_id  = TUYA_PRIVATE_CLUSTER_1_POWER_ON_BEHAVIOR_ID, 
	.zigbee_attribute_cluster_id = TUYA_PRIVATE_CLUSTER_1, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
	.zigbee_attribute_name = "STARTUP ON/OFF"
	},
	{
	.zigbee_attribute_id  = TUYA_PRIVATE_CLUSTER_1_SWITCH_MODE_ID, 
	.zigbee_attribute_cluster_id = TUYA_PRIVATE_CLUSTER_1, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
	.zigbee_attribute_name = "SWITCH MODE (SWITCH/SCENE)"
	},
	{
	.zigbee_attribute_id  = TUYA_PRIVATE_CLUSTER_1_SWITCH_TYPE_ID, 
	.zigbee_attribute_cluster_id = TUYA_PRIVATE_CLUSTER_1, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
	.zigbee_attribute_name = "SWITCH TYPE"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "CHILD LOCK (TRVZB/TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TURBO_MODE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "TURBO MODE (ZBMINI, ZBMICRO, ZBMINIR2, MINI-ZB2GS)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_OPEN_WINDOW_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "OPEN WINDOW (TRVZB/TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_FROST_PROTECTION_TEMPERATURE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "FROST PROTECTION [TRVZB 4°C...35°C, TP-WGZBA 5°C...15°C/0.5°C/x100]"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_IDLE_STEPS_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "IDLE STEPS (TRVZB)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_CLOSING_STEPS_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "CLOSING STEPS (TRVZB)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_VALVE_OPENING_LIMIT_VOLTAGE, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "VALVE OPENING LIMIT VOLTAGE [mV] (TRVZB)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_VALVE_CLOSING_LIMIT_VOLTAGE, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "VALVE CLOSING LIMIT VOLTAGE [mV] (TRVZB)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_VALVE_MOTOR_RUNNING_VOLTAGE, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "VALVE MOTOR RUNNING VOLTAGE [mV] (TRVZB)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_VALVE_OPENING_DEGREE, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "VALVE OPENING DEGREE [0-100%] (TRVZB)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_VALVE_CLOSING_DEGREE, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "VALVE CLOSING DEGREE [0-100%] (TRVZB)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_SENSOR_SELECT, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "TEMPERATURE SENSOR SELECT (TRVZB/ZB02DR2)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_EXTERNAL_TEMPERATURE_INPUT, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "EXTERNAL TEMPERATURE INPUT (TRVZBZ/ZB02DR2)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_EXTERNAL_HUMIDITY_INPUT, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
	.zigbee_attribute_name = "EXTERNAL HUMIDITY INPUT (TRVZB/ZB02DR2)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_ACCURACY, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "TEMPERATURE ACCURACY [-1°C...-0.2°C/0.2°C/x100] (TRVZB 1.3.0)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TRVZB_PID_MODE, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
	.zigbee_attribute_name = "PID MODE (TRVZB 1.4.4) - by@LukiSpajder"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_RELAY_OUTPUT_TYPE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
	.zigbee_attribute_name = "RELAY OUTPUT TYPE (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_NTC_TEMPERATURE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "NTC PROBE TEMPERATURE [°C x100] (TP-WGZBA, READ ONLY)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_OVERHEAT_ENABLE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "NTC OVERHEAT PROTECTION (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_OVERHEAT_TEMPERATURE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "NTC OVERHEAT TEMPERATURE [20°C...50°C/0.5°C/x100] (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_RADAR_ENABLE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "RADAR DETECTION (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_RADAR_SENSITIVITY_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "RADAR SENSITIVITY (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_RADAR_DND_ENABLE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "RADAR DO NOT DISTURB (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_DEFAULT_DISPLAY_PAGE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "SCREEN TEMPERATURE DISPLAY (TP-WGZBA 1.0.6)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_SCREEN_WORKING_BRIGHTNESS_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "SCREEN ACTIVE BRIGHTNESS [0-8] (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_SCREEN_STANDBY_BRIGHTNESS_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "SCREEN STANDBY BRIGHTNESS [0-8] (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_SCREEN_NIGHT_MODE_ENABLE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "SCREEN NIGHT MODE (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_SCREEN_NIGHT_BRIGHTNESS_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
	.zigbee_attribute_name = "SCREEN NIGHT BRIGHTNESS [0-8] (TP-WGZBA)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_HOLIDAY_ENABLE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "HOLIDAY MODE (TP-WGZBA 1.0.6)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TP_ANTI_STUCK_ENABLE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
	.zigbee_attribute_name = "ANTI-STUCK (TP-WGZBA 1.0.6)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_AC_CURRENT_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
	.zigbee_attribute_name = "AC CURRENT"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_AC_VOLTAGE_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
	.zigbee_attribute_name = "AC VOLTAGE"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_AC_POWER_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
	.zigbee_attribute_name = "AC ACTIVE POWER"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_AC_ENERGY_TODAY_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
	.zigbee_attribute_name = "ENERGY [kWh] (TODAY)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_AC_ENERGY_MONTH_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
	.zigbee_attribute_name = "ENERGY [kWh] (MONTH)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_AC_ENERGY_YESTERDAY_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
	.zigbee_attribute_name = "ENERGY [kWh] (YESTERDAY)"	
	},

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_OUTLET_CONTROL_PROTECT_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "OUTLET CONTROL PROTECT"	},
	
	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_UNITS_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "TEMPERATURE UNIT °C/°F"	},

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_CALIBRATION_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "TEMPERATURE CALIBRATION [-50°C..50°C/0.1°C/x100]" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_HUMIDITY_CALIBRATION_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
		.zigbee_attribute_name = "HUMIDITY CALIBRATION [-50°C..50°C/0.1°C/x100]" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_EXTERNAL_TRIGGER_MODE_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "EXTERNAL TRIGGER MODE" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "DETACHED RELAY MODE (ZBMINIR2, MINI-ZBD)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BITMAP,
		.zigbee_attribute_name = "DETACHED RELAY MODE (MINI-ZB2GS, ZBM5) - EP 1, BIT/CHANNEL" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_NETWORK_LED_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "NETWORK INDICATOR LED (ZBMINIR2, MINI-ZB2GS, ZBM5)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_STATE_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "DELAYED POWER-ON STATE (ZBMINIR2, MINI-ZB2GS - PER EP)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "DELAYED POWER-ON TIME [0.5 s] (1-7199 = 0.5-3599.5 s)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_DEVICE_WORK_MODE_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "DEVICE WORK MODE (ZBM5, READ ONLY: 0 END DEVICE, 1 ROUTER)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_ACTION_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "MOTOR CALIBRATION ACTION" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_STATUS_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "MOTOR CALIBRATION STATUS" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_MOTOR_RUN_STATUS_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "MOTOR RUN STATUS" },
	
	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_DIMMER_CALIBRATION_ACTION_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING,
		.zigbee_attribute_name = "DIMMER CALIBRATION ACTION" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_RT_IRRIGATION_DURATION_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
		.zigbee_attribute_name = "SWV REAL TIME DURATION" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_RT_IRRIGATION_VOLUME_ID, 
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
		.zigbee_attribute_name = "SWV REAL TIME VOLUME" },

	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_16BITMAP,
	.zigbee_attribute_name = "ENABLE OCCUPANCY ZONES"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_ILLUMINANCE_CALIBRATION_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S16,
	.zigbee_attribute_name = "ILLUMINANCE CALIBRATION (-1000 - 1000 [lx])"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_RADAR_SENSITIVITY_ID, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_S8,
	.zigbee_attribute_name = "RADAR SENSITIVITY (-6 - 6)"
	},
	{
	.zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_SPACIAL_LEARNING_CMD, 
	.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER, 
	.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_SET,
	.zigbee_attribute_name = "SPACIAL LEARNING (CMD) - 8 BYTES PAYLOAD"
	},

	{ .zigbee_attribute_id  = HEIMAN_CUSTOM_CLUSTER_SMOKE_CONCENTRATION_LEVEL_ID, 
		.zigbee_attribute_cluster_id = HEIMAN_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SMOKE CONCENTRATION LEVEL" },

	{ .zigbee_attribute_id  = HEIMAN_CUSTOM_CLUSTER_SMOKE_CHAMBER_CONT_LEVEL_ID, 
		.zigbee_attribute_cluster_id = HEIMAN_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SMOKE CHAMBER CONTAMINATION LEVEL" },

	{ .zigbee_attribute_id  = HEIMAN_CUSTOM_CLUSTER_SMOKE_CONCENTRATION_UNIT_ID, 
		.zigbee_attribute_cluster_id = HEIMAN_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SMOKE CONCENTRATION UNIT" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_FIRMWARE_VERSION_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U32,
		.zigbee_attribute_name = "FIRMWARE VERSION" },
	
	{ .zigbee_attribute_id  = LUMI_CUSTOM_SWITCH_OPERATION_MODE_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SWITCH MODE" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_POWER_ON_BEHAVIOR_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "POWER ON BEHAVIOR" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_POWER_OUTAGE_MEMORY_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "POWER OUTAGE MEMORY" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_FLIP_INDICATOR_LIGHT_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "FLIP INDICATOR LIGHT" },

    { .zigbee_attribute_id  = LUMI_CUSTOM_MINIMAL_DIMMING_RANGE_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "MINIMAL DIMMING RANGE (1% - 99%)" },

    { .zigbee_attribute_id  = LUMI_CUSTOM_MAXIMAL_DIMMING_RANGE_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "MAXIMAL DIMMING RANGE (2% - 100%)" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_OVERLOAD_PROTECTION_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_SINGLE,
		.zigbee_attribute_name = "OVERLOAD PROTECTION (100 - 3840W)" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_LED_INDICATOR_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "LED INDICATOR" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_CHARGING_PROTECTION_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "CHARGING PROTECTION" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_CHARGING_PROTECTION_POWER_LIMIT_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_SINGLE,
		.zigbee_attribute_name = "CHARGING PROTECTION LIMIT(0.1 - 2.0W)" },

	{ .zigbee_attribute_id  = LUMI_CUSTOM_CURTAIN_CALIBRATION_CMD_ID, 
		.zigbee_attribute_cluster_id = LUMI_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "CURTAIN CALIBRATION CMD" },

	{ .zigbee_attribute_id  = SLACKY_DIY_CUSTOM_CLUSTER_TX_POWER_ID, 
		.zigbee_attribute_cluster_id = SLACKY_DIY_CUSTOM_CLUSTER, 
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "TX POWER (MANUFACTURER CODE)" },

		{ .zigbee_attribute_id  = OSRAM_CUSTOM_CLUSTER_SAVE_STARTUP_PARAMS_CMD_ID,
		.zigbee_attribute_cluster_id = OSRAM_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "SAVE CURRENT STATE AS POWER ON STATE (CMD, MANUFACTURER CODE)" },

	{ .zigbee_attribute_id  = OSRAM_CUSTOM_CLUSTER_RESET_STARTUP_PARAMS_CMD_ID,
		.zigbee_attribute_cluster_id = OSRAM_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_NULL,
		.zigbee_attribute_name = "RESET POWER ON STATE (CMD, MANUFACTURER CODE)" },

	{ .zigbee_attribute_id  = OSRAM_CUSTOM_CLUSTER_SET_POWER_ON_STATE_CMD_ID,
		.zigbee_attribute_cluster_id = OSRAM_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U8,
		.zigbee_attribute_name = "SET POWER ON STATE (CMD, MANUFACTURER CODE)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_ENABLE_ID,
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "SNZB-09P ALARM SOUND ENABLE (MANUFACTURER CODE)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_ALARM_LIGHT_ENABLE_ID,
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "SNZB-09P ALARM LIGHT ENABLE (MANUFACTURER CODE)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "SNZB-09P ALARM SOUND TYPE" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_ALARM_VOLUME_LEVEL_ID,
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		.zigbee_attribute_name = "SNZB-09P ALARM VOLUME (0-3)" },

	{ .zigbee_attribute_id  = SONOFF_CUSTOM_CLUSTER_ALARM_DURATION_ID,
		.zigbee_attribute_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "SNZB-09P ALARM DURATION (1-900 [s])" },

	{ .zigbee_attribute_id  = IKEA_CUSTOM_CLUSTER_MOTION_ON_ONLY_WHEN_DARK_ID,
		.zigbee_attribute_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_BOOL,
		.zigbee_attribute_name = "VALLHORN TRIGGER MODE (MANUFACTURER CODE)" },

	{ .zigbee_attribute_id  = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_attribute_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_datatype_id = ESP_ZB_ZCL_ATTR_TYPE_U16,
		.zigbee_attribute_name = "VALLHORN ON DURATION (10-65534 [s], MANUFACTURER CODE)" }
		
};
	 

inline constexpr zigbee_attribute_value_t zigbee_attribute_values [] PROGMEM = {

	{
		.zigbee_attribute_id = ESP_ZB_ZCL_ATTR_ON_OFF_START_UP_ON_OFF,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0
	},
	{
		.zigbee_attribute_id = ESP_ZB_ZCL_ATTR_ON_OFF_START_UP_ON_OFF,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = ESP_ZB_ZCL_ATTR_ON_OFF_START_UP_ON_OFF,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "TOGGLE",
		.zigbee_attribute_value = 2
	},
	{
		.zigbee_attribute_id = ESP_ZB_ZCL_ATTR_ON_OFF_START_UP_ON_OFF,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "RESTORE",
		.zigbee_attribute_value = 0xFF
	},
	{
		.zigbee_attribute_id = 0x8002,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0
	},
	{
		.zigbee_attribute_id = 0x8002,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = 0x8002,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "RESTORE",
		.zigbee_attribute_value = 2
	},
	{
		.zigbee_attribute_id = 0x8001,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0
	},
	{
		.zigbee_attribute_id = 0x8001,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "ON WHEN SWITCH ON",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = 0x8001,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "ON WHEN SWITCH OFF",
		.zigbee_attribute_value = 2
	},
	{
		.zigbee_attribute_id = 0x5000,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0
	},
	{
		.zigbee_attribute_id = 0x5000,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = 0x0000,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG,
		.zigbee_attribute_value_name = "TOGGLE",
		.zigbee_attribute_value = 0
	},
	{
		.zigbee_attribute_id = 0x0000,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG,
		.zigbee_attribute_value_name = "MOMENTARY",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = 0x0000,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG,
		.zigbee_attribute_value_name = "MULTIFUNCTION",
		.zigbee_attribute_value = 2
	},
	{
		.zigbee_attribute_id = 0x0010,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG,
		.zigbee_attribute_value_name = "ON -> OFF",
		.zigbee_attribute_value = 0
	},
	{
		.zigbee_attribute_id = 0x0010,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG,
		.zigbee_attribute_value_name = "OFF -> ON",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = 0x0010,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF_SWITCH_CONFIG,
		.zigbee_attribute_value_name = "TOGGLE",
		.zigbee_attribute_value = 2
	},
	{
		.zigbee_attribute_id = 0xF001,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING,
		.zigbee_attribute_value_name = "START",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = 0xF001,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING,
		.zigbee_attribute_value_name = "STOP",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = 0xF002,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING,
		.zigbee_attribute_value_name = "DEFAULT",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = 0xF002,
		.zigbee_cluster_id = ESP_ZB_ZCL_CLUSTER_ID_WINDOW_COVERING,
		.zigbee_attribute_value_name = "REVERSE",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_POWER_ON_BEHAVIOR_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_POWER_ON_BEHAVIOR_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_POWER_ON_BEHAVIOR_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "RESTORE",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_SWITCH_MODE_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "SWITCH",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_SWITCH_MODE_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "SCENE",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_SWITCH_TYPE_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "TOGGLE",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_SWITCH_TYPE_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "STATE",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = TUYA_PRIVATE_CLUSTER_1_SWITCH_TYPE_ID,
		.zigbee_cluster_id = TUYA_PRIVATE_CLUSTER_1,
		.zigbee_attribute_value_name = "MOMENTARY",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TURBO_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x09
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TURBO_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x14
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_OPEN_WINDOW_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_OPEN_WINDOW_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_SENSOR_SELECT,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "INTERNAL",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_SENSOR_SELECT,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "EXTERNAL",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TRVZB_PID_MODE,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON/OFF",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TRVZB_PID_MODE,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "PID",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_OVERHEAT_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_OVERHEAT_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RADAR_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RADAR_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RADAR_DND_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RADAR_DND_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_SCREEN_NIGHT_MODE_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_SCREEN_NIGHT_MODE_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_HOLIDAY_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_HOLIDAY_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_ANTI_STUCK_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_ANTI_STUCK_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RELAY_OUTPUT_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "NORMALLY OPEN (NO)",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RELAY_OUTPUT_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "NORMALLY CLOSED (NC)",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RADAR_SENSITIVITY_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "LOW",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RADAR_SENSITIVITY_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "MEDIUM",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_RADAR_SENSITIVITY_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "HIGH",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_DEFAULT_DISPLAY_PAGE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "AMBIENT TEMPERATURE",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TP_DEFAULT_DISPLAY_PAGE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "TARGET TEMPERATURE",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_OUTLET_CONTROL_PROTECT_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_OUTLET_CONTROL_PROTECT_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},

	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_UNITS_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CELCIUS",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_TEMPERATURE_UNITS_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "FAHRENHEIT",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_EXTERNAL_TRIGGER_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "EDGE",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_EXTERNAL_TRIGGER_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "PULSE",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_EXTERNAL_TRIGGER_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "FOLLOWING (OFF)",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_EXTERNAL_TRIGGER_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "FOLLOWING (ON)",
		.zigbee_attribute_value = 0x82
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "NO",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "YES",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "NONE (ALL ATTACHED)",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CH 1",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CH 2",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CH 1 + CH 2",
		.zigbee_attribute_value = 0x03
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CH 3 (ZBM5-3C)",
		.zigbee_attribute_value = 0x04
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CH 1 + CH 3 (ZBM5-3C)",
		.zigbee_attribute_value = 0x05
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CH 2 + CH 3 (ZBM5-3C)",
		.zigbee_attribute_value = 0x06
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CH 1 + CH 2 + CH 3 (ZBM5-3C)",
		.zigbee_attribute_value = 0x07
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_NETWORK_LED_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_NETWORK_LED_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_STATE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_STATE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "0.5 s",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "1 s",
		.zigbee_attribute_value = 2
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "2 s",
		.zigbee_attribute_value = 4
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "5 s",
		.zigbee_attribute_value = 10
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "10 s",
		.zigbee_attribute_value = 20
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "30 s",
		.zigbee_attribute_value = 60
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "1 min",
		.zigbee_attribute_value = 120
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "5 min",
		.zigbee_attribute_value = 600
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "MAX (3599.5 s)",
		.zigbee_attribute_value = 7199
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "START AUTOMATIC",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "START MANUAL",
		.zigbee_attribute_value = 0x03
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CLEAR",
		.zigbee_attribute_value = 0x04
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "MANUAL 2 FULLY OPENED",
		.zigbee_attribute_value = 0x07
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "MANUAL 3 FULLY CLOSED",
		.zigbee_attribute_value = 0x08
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DIMMER_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "START CALIBRATION",
		//.zigbee_attribute_value = 0x01010103;
		.zigbee_attribute_value_str = "03010101"
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DIMMER_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "STOP CALIBRATION",
		//.zigbee_attribute_value = 0x02010103;
		.zigbee_attribute_value_str = "03010102"
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_DIMMER_CALIBRATION_ACTION_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CLEAR CALIBRATION",
		//.zigbee_attribute_value = 0x03010103;
		.zigbee_attribute_value_str = "03010103"
	},
	// A. Max Distance Limiters (0.0 m -> X m)
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0.0 - 4.0 m (ALL ZONES ENABLED)",
    .zigbee_attribute_value = 0xFF
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0.0 - 3.5 m",
    .zigbee_attribute_value = 0x7F
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0.0 - 3.0 m",
    .zigbee_attribute_value = 0x3F
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0.0 - 2.5 m",
    .zigbee_attribute_value = 0x1F
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0.0 - 2.0 m",
    .zigbee_attribute_value = 0x0F
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0.0 - 1.5 m",
    .zigbee_attribute_value = 0x07
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0.0 - 1.0 m (NEAR ONLY)",
    .zigbee_attribute_value = 0x03
  },

  // B. Near-Field Blanking (X m -> 4.0 m)
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "1.0 - 4.0 m (SKIP 0-1.0 m)",
    .zigbee_attribute_value = 0xFC
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "1.5 - 4.0 m (SKIP 0-1.5 m)",
    .zigbee_attribute_value = 0xF8
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "2.0 - 4.0 m (SKIP 0-2.0 m)",
    .zigbee_attribute_value = 0xF0
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "2.5 - 4.0 m (SKIP 0-2.5 m)",
    .zigbee_attribute_value = 0xE0
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "3.0 - 4.0 m (FAR ONLY)",
    .zigbee_attribute_value = 0xC0
  },

  // C. Mid-Room Windows (Start m -> End m)
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "1.0 - 3.5 m",
    .zigbee_attribute_value = 0x7C
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "1.0 - 3.0 m",
    .zigbee_attribute_value = 0x3C
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "1.0 - 2.5 m",
    .zigbee_attribute_value = 0x1C
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "1.0 - 2.0 m",
    .zigbee_attribute_value = 0x0C
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "1.5 - 3.0 m",
    .zigbee_attribute_value = 0x38
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "2.0 - 3.0 m",
    .zigbee_attribute_value = 0x30
  },

  // D. Obstacle Notch & Mute
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "0-1.5 m & 2.5-4.0 m (SKIP 1.5-2.5 m)",
    .zigbee_attribute_value = 0xE7
  },
  {
    .zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID,
    .zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
    .zigbee_attribute_value_name = "ALL ZONES DISABLED",
    .zigbee_attribute_value = 0x00
  },
	{
		.zigbee_attribute_id = LUMI_CUSTOM_SWITCH_OPERATION_MODE_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CONTROL RELAY",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_SWITCH_OPERATION_MODE_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "DECOUPLED",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_POWER_ON_BEHAVIOR_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_POWER_ON_BEHAVIOR_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "RESTORE",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_POWER_ON_BEHAVIOR_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_POWER_ON_BEHAVIOR_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "INVERTED",
		.zigbee_attribute_value = 0x03
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_POWER_OUTAGE_MEMORY_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_POWER_OUTAGE_MEMORY_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_FLIP_INDICATOR_LIGHT_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_FLIP_INDICATOR_LIGHT_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_LED_INDICATOR_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_LED_INDICATOR_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_CHARGING_PROTECTION_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_CHARGING_PROTECTION_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_CURTAIN_CALIBRATION_CMD_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "START",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_CURTAIN_CALIBRATION_CMD_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "STOP",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = LUMI_CUSTOM_CURTAIN_CALIBRATION_CMD_ID,
		.zigbee_cluster_id = LUMI_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "RESET",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SLACKY_DIY_CUSTOM_CLUSTER_TX_POWER_ID,
		.zigbee_cluster_id = SLACKY_DIY_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "0 dBm",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SLACKY_DIY_CUSTOM_CLUSTER_TX_POWER_ID,
		.zigbee_cluster_id = SLACKY_DIY_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "5 dBm",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SLACKY_DIY_CUSTOM_CLUSTER_TX_POWER_ID,
		.zigbee_cluster_id = SLACKY_DIY_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "10 dBm",
		.zigbee_attribute_value = 0x02
	},
		{
		.zigbee_attribute_id = OSRAM_CUSTOM_CLUSTER_SET_POWER_ON_STATE_CMD_ID,
		.zigbee_cluster_id = OSRAM_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = OSRAM_CUSTOM_CLUSTER_SET_POWER_ON_STATE_CMD_ID,
		.zigbee_cluster_id = OSRAM_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x03
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_LIGHT_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "OFF",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_LIGHT_ENABLE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "ON",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "SIREN CLASSIC",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "SIREN STEADY",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "TONE CHIRP",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "SIREN RISING",
		.zigbee_attribute_value = 0x03
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "TONE HI-LO",
		.zigbee_attribute_value = 0x04
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "SIREN WARNING",
		.zigbee_attribute_value = 0x05
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "SIREN RAPID",
		.zigbee_attribute_value = 0x06
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "TONE INTERMITTENT",
		.zigbee_attribute_value = 0x07
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "SIREN EMERGENCY",
		.zigbee_attribute_value = 0x08
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "TONE PULSE",
		.zigbee_attribute_value = 0x09
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CHIME DOORBELL (FW 1.1.9+)",
		.zigbee_attribute_value = 0x0A
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CHIME CLASSIC CLOCK (FW 1.1.9+)",
		.zigbee_attribute_value = 0x0B
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CHIME ELECTRONIC CLOCK (FW 1.1.9+)",
		.zigbee_attribute_value = 0x0C
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CHIME BRIGHT (FW 1.1.9+)",
		.zigbee_attribute_value = 0x0D
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "CHIME SOFT (FW 1.1.9+)",
		.zigbee_attribute_value = 0x0E
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_VOLUME_LEVEL_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "LOW",
		.zigbee_attribute_value = 0x00
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_VOLUME_LEVEL_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "MEDIUM",
		.zigbee_attribute_value = 0x01
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_VOLUME_LEVEL_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "HIGH",
		.zigbee_attribute_value = 0x02
	},
	{
		.zigbee_attribute_id = SONOFF_CUSTOM_CLUSTER_ALARM_VOLUME_LEVEL_ID,
		.zigbee_cluster_id = SONOFF_CUSTOM_CLUSTER,
		.zigbee_attribute_value_name = "MAX",
		.zigbee_attribute_value = 0x03
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_ONLY_WHEN_DARK_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "ALWAYS",
		.zigbee_attribute_value = 0
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_ONLY_WHEN_DARK_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "ONLY WHEN DARK",
		.zigbee_attribute_value = 1
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "30 s",
		.zigbee_attribute_value = 30
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "1 min",
		.zigbee_attribute_value = 60
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "2 min",
		.zigbee_attribute_value = 120
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "3 min",
		.zigbee_attribute_value = 180
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "5 min",
		.zigbee_attribute_value = 300
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "10 min",
		.zigbee_attribute_value = 600
	},
	{
		.zigbee_attribute_id = IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID,
		.zigbee_cluster_id = IKEA_CUSTOM_CLUSTER_MOTION_SENSOR,
		.zigbee_attribute_value_name = "15 min",
		.zigbee_attribute_value = 900
	}
};

inline const Tuya_datapoint_desc_t Tuya_datapoints[] PROGMEM = {

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PIR_ILLUMINANCE_SENSOR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => low, 1 => medium, 2 => high" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PIR_ILLUMINANCE_SENSOR_KEEP_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Keep Time",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => 10s, 1 => 30s, 2 => 60 s, 3 => 120 s" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PIR_ILLUMINANCE_SENSOR_ILLUMINANCE_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance Interval",
    .Tuya_datapoint_description = "Brightness acquisition interval.<br>"
																	"Enter numeric value between 1 and 720 [min]." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_TS020C_SENSOR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => low, 1 => medium, 2 => high" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_TS020C_SENSOR_KEEP_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Keep Time",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => 10s, 1 => 30s, 2 => 60 s, 3 => 120 s" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_TS020C_ILLUMINANCE_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance Interval",
    .Tuya_datapoint_description = "Brightness acquisition interval.<br>"
																	"Enter numeric value between 1 and 720 [min]." },

		{ .z2s_device_desc_id 	 		= Z2S_DEVICE_DESC_TUYA_SZLM04U_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SZLM04U_SENSOR_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Fading Time",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 300 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_ILLUZONE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PIR_ILLUMINANCE_SENSOR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => low), 1 => medium, 2 => high" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_ILLUZONE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PIR_ILLUMINANCE_SENSOR_KEEP_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Keep Time",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => 10s, 1 => 30s, 2 => 60 s, 3 => 120 s" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_ILLUZONE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PIR_ILLUMINANCE_SENSOR_ILLUMINANCE_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance Interval",
    .Tuya_datapoint_description = "Brightness acquisition interval<br>"
																	"Enter numeric value between 1 and 720 [min]." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_ALARM,
    .Tuya_datapoint_id 		 			= MOES_ALARM_DURATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Alarm Duration",
    .Tuya_datapoint_description = "Alarm duration 1- 1800 [s]." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_ALARM,
    .Tuya_datapoint_id 		 			= MOES_ALARM_MELODY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Alarm Melody",
    .Tuya_datapoint_description = "Enter numeric value between 0 - 17." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_ALARM,
    .Tuya_datapoint_id 		 			= MOES_ALARM_VOLUME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Alarm Volume",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 =>low, 1 =>medium, 2 => high" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_ALARM,
    .Tuya_datapoint_id 		 			= MOES_ALARM_SWITCH_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Alarm On/Off",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => OFF, 1 => ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Radar Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 9." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_MINIMUM_DETECTION_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Detection Range (nearest distance)",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 80 / 1 = 10 [cm]<br>"
																	"kind request - please verify scale and let me know ;)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_MAXIMUM_DETECTION_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Detection Range (farthest distance)",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 80 / 1 = 10 [cm]<br>"
																	"kind request - please verify scale and let me know ;)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_ENTRY_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Sensitivity Threshold",
    .Tuya_datapoint_description = "Triggered for the first time when the target "
																	"enters the detection range.<br>"
																	"Enter numeric value between 0 and 9." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_ENTRY_DISTANCE_INDENTATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Entry Distance Indentation",
    .Tuya_datapoint_description = "This parameter is used for indenting the detection distance "
																	"of the sensor inwards (for reducing/eliminating false triggers).<br>"
																	"Enter numeric value between 0 and 80 / 1 = 10 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_ENTRY_FILTER_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Entry Filter Time",
    .Tuya_datapoint_description = "Time threshold for the initial detection "
																	"once a target enters the detection area "
																	"(for reducing/eliminating false triggers "
																	"when sensor first detects motion).<br>"
																	"Enter numeric value between 0 and 100 / 1 = 0.1 [s]" },
	
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_DEPARTURE_DELAY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Departure Delay",
    .Tuya_datapoint_description = "This is a motion clearance timer, which holds "
																	"the state of the sensor to occupied "
																	"for the set duration (default 15 s).<br>"
																	"Enter numeric value between 1 and 1500 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_BLOCK_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Block Time",
    .Tuya_datapoint_description = "used to add a delay for re-detection when "
																	"the occupancy goes from True to False. "
																	"Adding X seconds, the sensor will not "
																	"detect presence again until he timer "
																	"expires for reducing/eliminating "
																	"false triggers caused by edge "
																	"interference (default: 2,5 s).<br>"
																	"Enter numeric value between 0 and 100 / 1 = 0.1 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_SWITCH_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Breaker/switch mode",
    .Tuya_datapoint_description = "Enter numeric value: <br>"
																	"0 => standard (remotely controlled), "
																	"1 => local (automatic)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_SWITCH_STATE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Breaker/switch state (standard mode)",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn switch OFF, "
																	"1 => turn switch ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_SENSOR_STATE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Sensor state",
    .Tuya_datapoint_description = "The radar sensor can be set in four states: <br>on, off, occupied and unoccupied.<br>"
																	"0 => turn sensor ON<br>"
																	"1 => turn sensor OFF<br>"
																	"2 => set sensor to OCCUPIED (permanently)<br>"
																	"3 => set sensor to UNOCCUPIED (permanently)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_RELAY_ILLUMINANCE_THRESHOLD_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance_Threshold",
    .Tuya_datapoint_description = "The Illuminance Threshold is used when the Breaker Mode is set to local. "
																	"When the illuminance is below the threshold, the relay is turned on/off normally "
																	"When the illuminance is above the threshold, the relay will not be turned on/off "
																	"regardless of detected presence. Default value is 420 lx<br>"
																	"Enter numeric value between 0 and 4200 / 1 = 0.1 [lx]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_3PHASES_ELECTRICITY_METER,
    .Tuya_datapoint_id 		 			= TUYA_3PHASES_ELECTRICITY_METER_UPDATE_FREQUENCY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Measurement update frequency",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },
		
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_1PHASE_V1_ELECTRICITY_METER,
    .Tuya_datapoint_id 		 			= TUYA_1PHASE_V1_ELECTRICITY_METER_UPDATE_FREQUENCY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Measurement update frequency",
    .Tuya_datapoint_description = "Enter numeric value between 30 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR,
    .Tuya_datapoint_id 		 			= TUYA_GAS_DETECTOR_RINGTONE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Alarm Ringtone",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 4 to select melody number (1 - 5)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR,
    .Tuya_datapoint_id 		 			= TUYA_GAS_DETECTOR_ALARM_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Alarm Duration",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 180 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR,
    .Tuya_datapoint_id 		 			= TUYA_GAS_DETECTOR_SELF_TEST_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Selftest",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn Selftest OFF, 1 => turn Selftest ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR,
    .Tuya_datapoint_id 		 			= TUYA_GAS_DETECTOR_SILENCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Silence",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn Silence OFF, 1 => turn Silence ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR,
    .Tuya_datapoint_id 		 			= TUYA_CO_GAS_DETECTOR_SELF_TEST_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Selftest",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn Selftest OFF, 1 => turn Selftest ON" },
	
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR,
    .Tuya_datapoint_id 		 			= TUYA_CO_GAS_DETECTOR_MAX_GAS_ALARM_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Gas alarm value (%LEL)",
    .Tuya_datapoint_description = "Enter numeric value between 100 and 20000:<br>"
																	"100 => 0.1, 20000 => 20, step 100 (0.1)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR,
    .Tuya_datapoint_id 		 			= TUYA_CO_GAS_DETECTOR_MAX_CO_ALARM_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "CO alarm value (ppm)",
    .Tuya_datapoint_description = "Enter numeric value between 10 and 1000:<br>"
																	"with step 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_VIBRATION_SENSOR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 50: <br>"
																	"1 => minimal, 50 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR_2,
    .Tuya_datapoint_id 		 			= TUYA_VIBRATION_SENSOR_2_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => low<br>"
																	"1 => medium<br>"
																	"2 => high" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_TEMPERATURE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 3 and 10: <br>"
																	"3 => 0.3°C, 10 => 1.0°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_MOISTURE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Moisture Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 5: <br>"
																	"1 => 1%, 5 => 5%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_REFRESH_FREQUENCY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Measurement update frequency",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 60: <br>"																	
																	"5 => 5 [min], 60 => 60 [min]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20: <br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_SOIL_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_TEMPERATURE_SAMPLING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Air T/H sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_SOIL_SAMPLING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_SOIL_WARNING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture alarm value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_2_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_2_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20: <br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_2_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_2_SOIL_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_2_TEMPERATURE_SAMPLING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Air T/H sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_2_SOIL_SAMPLING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_3F_2_SOIL_WARNING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture alarm value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_4F_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20: <br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_4F_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_4F_SOIL_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_4F_ILLUMINANCE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance calibration",
    .Tuya_datapoint_description = "Enter numeric value between -1000 lx and 1000 lx" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_4F_SOIL_SAMPLING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_4F_SOIL_WARNING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture alarm value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 [%]" },

	//5F
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_5F_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20: <br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_5F_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_5F_SOIL_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_5F_ILLUMINANCE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance calibration",
    .Tuya_datapoint_description = "Enter numeric value between -15 lx and 1000 lx" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_5F_SOIL_SAMPLING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil moisture sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F,
    .Tuya_datapoint_id 		 			= TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_WARNING_LEVEL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Soil fertility alarm value",
    .Tuya_datapoint_description = "Enter numeric value between 100 and 5000 [uS/cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_4IN1_MOTION_DETECTION_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 19: <br>"
																	"0 => minimal, 19 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_4IN1_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Keep Time",
    .Tuya_datapoint_description = "Time to keep sensor active after detection.<br>"
																	"Enter numeric value between 0 and 28800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_4IN1_ILLUMINANCE_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 720 [min]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_4IN1_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_4IN1_LED_INDICATOR_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn OFF, 1 => turn ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_4IN1_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_4IN1_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20: <br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZE_MD_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 19: <br>"
																	"0 => minimal, 19 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZE_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Keep Time",
    .Tuya_datapoint_description = "Time to keep sensor active after detection.<br>"
																	"Enter numeric value between 0 and 28800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZE_ILLUMINANCE_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 720 [min]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZE_LED_INDICATOR_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn OFF, 1 => turn ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZK_MD_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 10: <br>"
																	"0 => minimal, 10 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZK_SD_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Static Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 10: <br>"
																	"0 => minimal, 10 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZK_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Detection Distance",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 500 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZK_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Keep Time",
    .Tuya_datapoint_description = "Time to keep sensor active after detection.<br>"
																	"Enter numeric value between 10 and 28800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZK_LED_INDICATOR_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn OFF, 1 => turn ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZK_ANTI_INTERFERENCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Anti-interference function",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => turn OFF, 1 => turn ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_MD_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 10: <br>"
									"0 => minimal, 10 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_SD_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Static Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 10: <br>"
									"0 => minimal, 10 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Detection Distance",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 500 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Keep Time",
    .Tuya_datapoint_description = "Time to keep sensor active after detection.<br>"
									"Enter numeric value between 0 and 28800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_ANTI_INTERFERENCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Anti-interference function",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
									"0 => turn OFF, 1 => turn ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_ILLUMINANCE_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 720 [min]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
									"0 => Celsius, 1 => Fahrenheit" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_LED_INDICATOR_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
									"0 => turn OFF, 1 => turn ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30% and 30%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG204ZX_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20: <br>"
									"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG104PLV,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG104PLV_SAMPLING_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 1200 [s]<br>"
																	"with step 5 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG104PLV,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG104PLV_SAMPLING_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance calibration",
    .Tuya_datapoint_description = "Enter numeric value between -1000 and 1000 [lux]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR_2,
    .Tuya_datapoint_id 		 			= TUYA_RAIN_SENSOR_2_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 9: <br>"
																	"1 => minimal, 50 => maximal sensitivity" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR_2,
    .Tuya_datapoint_id 		 			= TUYA_RAIN_SENSOR_2_ILLUMINANCE_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Illuminance sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 480 [min]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_2,
    .Tuya_datapoint_id 		 			= TUYA_SMOKE_DETECTOR_2_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => low, 1 => medium, 2 => high sensitivity" },
  
  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_REPORT_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature reporting interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 120 [min]" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_HUMIDITY_REPORT_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity reporting interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 120 [min]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 3 and 10<br>"
																	"1 = 0.1°C" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_HUMIDITY_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 3 and 10 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_2,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_2,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20<br>"
																	"1 = 0.1°C" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_2,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30 and 30 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_3,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_3,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 3 and 10<br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_1_PIR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "PIR Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => low, 1 => medium, 2 => high sensitivity" },
	
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_REPORT_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature reporting interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 120 [min]" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_HUMIDITY_REPORT_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity reporting interval",
    .Tuya_datapoint_description = "Enter numeric value between 1 and 120 [min]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 3 and 10<br>"
																	"1 = 0.1°C" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_HUMIDITY_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity sensitivity",
    .Tuya_datapoint_description = "Enter numeric value between 3 and 10 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20<br>"
																	"1 = 0.1°C" },

  { .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30 and 30 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_1_PIR_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "PIR Time",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => 15 [s], 1 => 30 [s], 2 => 60 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS,
    .Tuya_datapoint_id 		 			= TUYA_FINGERBOT_PLUS_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "working Mode",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => click, 1 => switch, 2 => program" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS,
    .Tuya_datapoint_id 		 			= TUYA_FINGERBOT_PLUS_LOWER_LIMIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Lower Limit",
    .Tuya_datapoint_description = "Enter numeric value: 51 - 100 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS,
    .Tuya_datapoint_id 		 			= TUYA_FINGERBOT_PLUS_UPPER_LIMIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Upper Limit",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 50 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS,
    .Tuya_datapoint_id 		 			= TUYA_FINGERBOT_SUSTAIN_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Sustain Time",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS,
    .Tuya_datapoint_id 		 			= TUYA_FINGERBOT_PLUS_REVERSE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Reverse Mode",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set reverse mode OFF<br>"
																	"1 => set reverse mode ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS,
    .Tuya_datapoint_id 		 			= TUYA_FINGERBOT_PLUS_TOUCH_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Touch control",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set touch control OFF<br>"
																	"1 => set touch control turn ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_STATIC_DETECTION_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Static Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_STATIC_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Static Detection Distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 1000 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Presence Keep Time",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 28800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_INDICATOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED Indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set indicator OFF<br>"
																	"1 => set indicator ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_MOTION_DETECTION_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Motion Detection Mode",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => PIR, 1 => PIR + radar, 2 => radar" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_MOTION_DETECTION_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion Detection Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10"
																	"Only for firmware version >= 0122052017" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_5_PRESENCE_TIMEOUT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Presence Timeout",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 180 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_5_MOVE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Move Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_5_BREATH_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Breath Sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_5_MOVE_DETECTION_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Move Maximum Range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 with step 10 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_5_MOVE_DETECTION_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Move Minimum Range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 with step 10 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_5_BREATH_DETECTION_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Breath Maximum Range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 with step 10 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_5_BREATH_DETECTION_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Breath Minimum Range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 with step 10 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_ZWT_ZWT198,
    .Tuya_datapoint_id 		 			= TUYA_ZWT_ZWT198_SENSOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature Sensor Selection",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => internal, 1 => external, 2 => both" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_ZWT_ZWT198,
    .Tuya_datapoint_id 		 			= TUYA_ZWT_ZWT198_BACKLIGHT_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Backlight intensity",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => off, 1 => low, 2 => medium, 3 => high" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_ZWT_ZWT198,
    .Tuya_datapoint_id 		 			= TUYA_ZWT_ZWT198_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature correction",
    .Tuya_datapoint_description = "Enter numeric value between -99 and 99 "
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_ZWT_ZWT100,
    .Tuya_datapoint_id 		 			= TUYA_ZWT_ZWT198_SENSOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature Sensor Selection",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => internal, 1 => external, 2 => both" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_ZWT_ZWT100,
    .Tuya_datapoint_id 		 			= TUYA_ZWT_ZWT198_BACKLIGHT_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Backlight intensity",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => off, 1 => low, 2 => medium, 3 => high" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_ZWT_ZWT100,
    .Tuya_datapoint_id 		 			= TUYA_ZWT_ZWT198_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature correction",
    .Tuya_datapoint_description = "Enter numeric value between -99 and 99 "
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_STATE_COVER_POSITION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Cover position (%)",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Cover calibration",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set calibration OFF<br>"
																	"1 => set calibration ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_STATE_MOTOR_REVERSAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Motor reversal",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set motor reversal OFF<br>"
																	"1 => set motor reversal ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_BACKLIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Backlight",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set backlight OFF<br>"
																	"1 => set backlight ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_STATE_CHILD_LOCK_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Child lock",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set child lock OFF<br>"
																	"1 => set child lock ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_CURRYSMARTER_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_STATE_COVER_POSITION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Cover position (%)",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100%" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_CURRYSMARTER_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Cover calibration",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => start automatic calibration" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_CURRYSMARTER_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_STATE_MOTOR_REVERSAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Motor reversal",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set motor reversal OFF<br>"
																	"1 => set motor reversal ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_CURRYSMARTER_COVER,
    .Tuya_datapoint_id 		 			= CURRYSMARTER_COVER_BACKLIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Backlight",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set backlight to HIGH<br>"
																	"1 => set backlight to LOW"
																	"2 => set backlight to OFF" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_CURRYSMARTER_COVER,
    .Tuya_datapoint_id 		 			= MOES_COVER_STATE_CHILD_LOCK_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Child lock",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set child lock OFF<br>"
																	"1 => set child lock ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_DEPARTURE_DELAY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Presence keep time",
    .Tuya_datapoint_description = "Enter numeric value: 3 - 600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_RADAR_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion range detection",
    .Tuya_datapoint_description = "Enter numeric value: 150 - 600 [cm]<br>"
																	" with step 75 cm" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_RADAR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion detection sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 7" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_PRESENCE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motionless detection sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 7" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_DEPARTURE_DELAY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Presence keep time",
    .Tuya_datapoint_description = "Enter numeric value: 3 - 600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_RADAR_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion range detection",
    .Tuya_datapoint_description = "Enter numeric value: 150 - 600 [cm]<br>"
																	" with step 75 cm" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_RADAR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion detection sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 7" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_PRESENCE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motionless detection sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 7" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_PS10B2_WORK_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Work mode",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => manual<br>"
																	"1 => auto" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_PS10B2_LUX_VALUE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Lux threshold",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => 10 lux<br>"
																	"1 => 20 lux<br>"
																	"2 => 50 lux<br>"
																	"3 => 24h (ignore light)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_PS10B2_OUTPUT_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Output time",
    .Tuya_datapoint_description = "Enter numeric value: 10 - 1800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_PS10B2_OUTPUT_SWITCH_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Output switch",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => OFF<br>"
																	"1 => ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_NEO_PS10B2_LED_SWITCH_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => OFF<br>"
																	"1 => ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_NONE_DELAY_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Hold delay time",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 28800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_INDICATOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set indicator OFF<br>"
																	"1 => set indicator ON" },
	
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_MOVE_DETECTION_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Move detection maximal distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 1000 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_MOVE_DETECTION_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Move detection minimal distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 1000 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_SMALL_MOVE_DETECTION_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Small move detection maximal distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_SMALL_MOVE_DETECTION_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Small move detection minimal distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_BREATH_DETECTION_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Breath detection maximal distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_BREATH_DETECTION_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Breath detection minimal distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_MOVE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Move sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_SMALL_MOVE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Small move sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205Z_BREATH_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Breath sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_LM_DETECTION_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Large motion detection sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_LM_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Large motion detection distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 1000 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_MM_DETECTION_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Medium motion detection sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_MM_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Medium motion detection distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_SM_DETECTION_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Small motion detection sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_SM_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Small motion detection distance",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Fading time",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 28800 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_MINIMUM_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Minimum range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZG205ZA_INDICATOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set indicator OFF<br>"
																	"1 => set indicator ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM100S2_RADAR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Radar sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 9" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM100S2_MINIMUM_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Minimal range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 950 [cm]/step 15 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM100S2_MAXIMUM_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Maximal range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 950 [cm]/step 15 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM100S2_DETECTION_DELAY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Detection delay",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 100/1 = 0.1 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM100S2_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Fading time",
    .Tuya_datapoint_description = "Enter numeric value: 5 - 1500/1 = 0.1 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM10024GV3_MOVE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motion sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 10" },

	{ .z2s_device_desc_id 	 		  = Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM10024GV3_MIN_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Minimal range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]/step 50 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM10024GV3_MAX_DETECTION_DISTANCE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Maximal range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 900 [cm]/step 50 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM10024GV3_PRESENCE_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Presence sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 1 - 10" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_ZYM10024GV3_PRESENCE_TIMEOUT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Fading time",
    .Tuya_datapoint_description = "Enter numeric value: 1 - 15000 [s]" },

	//wzm100
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_WZM100_RADAR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Radar sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 1 - 9" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_WZM100_MINIMUM_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Minimal range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 1000 [cm]/step 10 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_WZM100_MAXIMUM_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Maximal range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 1000 [cm]/step 10 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_WZM100_INTERVAL_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Interval time",
    .Tuya_datapoint_description = "Enter numeric value: 1 - 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_WZM100_DETECTION_DELAY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Detection delay",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 100/1 = 0.1 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_WZM100_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Fading time",
    .Tuya_datapoint_description = "Enter numeric value: 5 - 1500 [s]/step 5 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_SZLR08T_DETECTION_RANGE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Detection range",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 600 [cm]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_SZLR08T_RADAR_SENSITIVITY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Radar sensitivity",
    .Tuya_datapoint_description = "Enter numeric value: 0 - 9" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_SZLR08T_FADING_TIME_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Fading time",
    .Tuya_datapoint_description = "Enter numeric value: 5 - 300 [s]/step 1 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_SZLR08T_RADAR_SWITCH_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Radar switch (notifications off/on)",
    .Tuya_datapoint_description = "Enter numeric value: 0 (OFF) or 1(ON)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_SZLR08T_LED_INDICATOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "LED indicator (off/on)",
    .Tuya_datapoint_description = "Enter numeric value: 0 (OFF) or 1(ON)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_SZLR08T_RELAY_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Relay mode",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => AUTO<br>"
																	"1 => MANUAL"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T,
    .Tuya_datapoint_id 		 			= TUYA_PRESENCE_SENSOR_SZLR08T_RADAR_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Radar mode",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => PEOPLE ON<br>"
																	"1 => PEOPLE OFF"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_MOTOR_THRUST_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Motor thrust",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => strong<br>"
																	"1 => middle<br>"
																	"2 => weak" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_DISPLAY_BRIGHTNESS_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Display brightness",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => high<br>"
																	"1 => medium<br>"
																	"2 => low" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_SCREEN_ORIENTATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Screen orientation",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => up<br>"
																	"1 => down" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_HYSTERESIS_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Hysteresis",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => set PID mode<br>"
																	"1 => set 0/1 mode" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_COMFORT_TEMPERATURE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature (COMFORT)",
    .Tuya_datapoint_description = "Enter numeric value between 50 and 300<br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_ECO_TEMPERATURE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature (ECO)",
    .Tuya_datapoint_description = "Enter numeric value between 50 and 300<br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_HOLIDAY_TEMPERATURE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature (HOLIDAY)",
    .Tuya_datapoint_description = "Enter numeric value between 50 and 300<br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_FROST_PROTECTION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Frost protection (on/off)",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 1" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z,
    .Tuya_datapoint_id 		 			= TUYA_TS0601_TRV_TRV602Z_MAXIMAL_TEMPERATURE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Maximal temperature",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 350<br>"
																	"1 = 0.1°C" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP,
    .Tuya_datapoint_id 		 			= TUYA_DIN_RCBO_EM_POWER_OUTAGE_MEMORY_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Power outage memory",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => OFF<br>"
																	"1 => ON<br>"
																	"2 => RESTORE" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP,
    .Tuya_datapoint_id 		 			= TUYA_DIN_RCBO_EM_CHILD_LOCK_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Child lock",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => OFF<br>"
																	"1 => ON" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_LEVEL_SENSOR_INSTALLATION_HEIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Distance between sensor and tank bottom",
    .Tuya_datapoint_description = "Enter numeric value between 10 and 400 [cm]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_LEVEL_SENSOR_MAX_DEPTH_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Distance between sensor and maximal level",
    .Tuya_datapoint_description = "Enter numeric value between 10 and 400 [cm]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_LEVEL_SENSOR_MAX_SET_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Maximal percentage",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 [%]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_LEVEL_SENSOR_MIN_SET_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Minimal percentage",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 [%]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_LEVEL_SENSOR_MIN_SET_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Minimal percentage",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 [%]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_DUAL_WATER_VALVE,
    .Tuya_datapoint_id 		 			= TUYA_DUAL_WATER_VALVE_V1_COUNTDOWN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Valve #1 countdown",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 1440 [min]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_DUAL_WATER_VALVE,
    .Tuya_datapoint_id 		 			= TUYA_DUAL_WATER_VALVE_V2_COUNTDOWN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Valve #2 countdown",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 1440 [min]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_PH_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "pH maximal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 140"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_PH_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "pH minimal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 140"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_EC_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Electrical Conductivity maximal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 20000 [uS/cm]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_EC_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Electrical Conductivity minimal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 20000 [uS/cm]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_ORP_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Oxidation Reduction Potential maximal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 1200 [mV]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_ORP_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Oxidation Reduction Potential minimal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 1200 [mV]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_ORP_MAX_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Free Chlorine maximal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 40 [mg/L]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_ORP_MIN_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Free Chlorine minimal value",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 40 [mg/L]"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR,
    .Tuya_datapoint_id 		 			= TUYA_SMART_POOL_SENSOR_BACKLIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Backlight",
    .Tuya_datapoint_description = "Enter numeric value between 0 (OFF) and 1 (ON)"},

	//wq
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_QUALITY_MONITOR_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Mode",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Freshwater<br>"
																	"1 => Seawater" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_QUALITY_MONITOR_SAMPLING_INTERVAL_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 1200 [s]"
																	"<br>with step 5s" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_QUALITY_MONITOR_PROBE_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Probe temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20"
																	"<br> 1 = 0.1 °C"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_QUALITY_MONITOR_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -200 and 200"
																	"<br> 1 = 0.01 °C"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR,
    .Tuya_datapoint_id 		 			= TUYA_WATER_QUALITY_MONITOR_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -1000 and 1000"
																	"<br> 1 = 0.01 %"},

	//heat meter
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_HEAT_METER,
    .Tuya_datapoint_id 		 			= TUYA_HEAT_METER_REPORT_PERIOD_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Report period",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => 1h<br>"
																	"1 => 2h<br>"
																	"2 => 3h<br>"
																	"3 => 4h<br>"
																	"4 => 6h<br>"
																	"5 => 8h<br>"
																	"6 => 12h<br>"
																	"7 => 24h<br>"
																	"8 => 48h<br>"
																	"9 => 72h" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_HEAT_METER,
    .Tuya_datapoint_id 		 			= TUYA_HEAT_METER_METERING_SWITCH_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Heat metering switch",
    .Tuya_datapoint_description = "Enter numeric value between 0 (OFF) and 1 (ON)" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_NTC_PROBE_NTC_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "NTC probe temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -50 and 50"
																	"<br> 1 = 0.1 °C"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_NTC_PROBE_TEMPERATURE_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature calibration",
    .Tuya_datapoint_description = "Enter numeric value between -20 and 20"
																	"<br> 1 = 0.1 °C"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_NTC_PROBE_HUMIDITY_CALIBRATION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Humidity calibration",
    .Tuya_datapoint_description = "Enter numeric value between -30 and 30"
																	"<br> 1 = 1%"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_NTC_PROBE_TEMPERATURE_SAMPLING_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Temperature sampling interval",
    .Tuya_datapoint_description = "Enter numeric value between 5 and 3600 [s]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE,
    .Tuya_datapoint_id 		 			= TUYA_TH_SENSOR_NTC_PROBE_TEMPERATURE_UNIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature unit",
    .Tuya_datapoint_description = "Enter numeric value:<br>"
																	"0 => Celsius, 1 => Fahrenheit" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_230W,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_BACKLIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Backlight intensity (%)",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 [%]" },


	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_230W,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_CONTROL_ALGORITHM_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Control alogrithm",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => TPI_UFH<br>"
      "1 => TPI_RAD<br>"
    	"2 => TPI_ELE<br>"
      "3 => HIS_02<br>"
      "4 => HIS_04<br>"
    	"5 => HIS_06<br>"
      "6 => HIS_08<br>"
      "7 => HIS_10<br>"
      "8 => HIS_20<br>"
      "9 => HIS_30<br>"
      "10 => HIS_40<br>"},
			
			
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_230W,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_TEMPERATURE_RESOLUTION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature resolution",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => ONE"
      "1 => FIVE" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_230W,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_COMFORT_FLOOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Comfort floor",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => OFF<br>"
      "1 => LEVEL 1<br>"
    	"2 => LEVEL 2<br>"
      "3 => LEVEL 3<br>"
      "4 => LEVEL 4<br>"
    	"5 => LEVEL 5<br>" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_BATB,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_BACKLIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Backlight intensity (%)",
    .Tuya_datapoint_description = "Enter numeric value between 10 and 100 with step 10 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_BATB,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_CONTROL_ALGORITHM_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Control alogrithm",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => TPI_UFH<br>"
      "1 => TPI_RAD<br>"
    	"2 => TPI_ELE<br>"
      "3 => HIS_02<br>"
      "4 => HIS_04<br>"
    	"5 => HIS_06<br>"
      "6 => HIS_08<br>"
      "7 => HIS_10<br>"
      "8 => HIS_20<br>"
      "9 => HIS_30<br>"
      "10 => HIS_40<br>"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_BATB,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_TEMPERATURE_RESOLUTION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Temperature resolution",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => ONE"
      "1 => FIVE" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_E40,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_BACKLIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Backlight intensity (%)",
    .Tuya_datapoint_description = "Enter numeric value between 0 and 100 with step 10 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_E40,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_CONTROL_ALGORITHM_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Control alogrithm",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => TPI_UFH<br>"
      "1 => TPI_RAD<br>"
    	"2 => TPI_ELE<br>"
      "3 => HIS_02<br>"
      "4 => HIS_04<br>"
    	"5 => HIS_06<br>"
      "6 => HIS_08<br>"
      "7 => HIS_10<br>"
      "8 => HIS_20<br>"
      "9 => HIS_30<br>"
      "10 => HIS_40<br>"},

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_E40,
    .Tuya_datapoint_id 		 			= ENGO_EONE_E40_COMFORT_FLOOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Comfort floor",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => OFF<br>"
      "1 => LEVEL 1<br>"
    	"2 => LEVEL 2<br>"
      "3 => LEVEL 3<br>"
      "4 => LEVEL 4<br>"
    	"5 => LEVEL 5<br>" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_BATW,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_BACKLIGHT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Backlight intensity (%)",
    .Tuya_datapoint_description = "Enter numeric value between 10 and 100 with step 10 [%]" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_BATW,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_CONTROL_ALGORITHM_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Control alogrithm",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => TPI_UFH<br>"
      "1 => TPI_RAD<br>"
    	"2 => TPI_ELE<br>"
      "3 => HIS_02<br>"
      "4 => HIS_04<br>"
    	"5 => HIS_06<br>"
      "6 => HIS_08<br>"
      "7 => HIS_10<br>"
      "8 => HIS_20<br>"
      "9 => HIS_30<br>"
      "10 => HIS_40<br>"},
			
	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_TS0601_EONE_BATW,
    .Tuya_datapoint_id 		 			= ENGO_EONE_230W_COMFORT_FLOOR_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Warm floor",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => OFF<br>"
      "1 => 7 min<br>"
    	"2 => 11 min<br>"
      "3 => 15 min<br>"
      "4 => 19 min<br>"
    	"5 => 23 min<br>" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR,
    .Tuya_datapoint_id 		 			= MOES_SHADES_DRIVE_MOTOR_SET_UPPER_LIMIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Set upper limit",
    .Tuya_datapoint_description = 
			"Saves the current position as the upper limit.<br>"
			"Move the blind to the top first, then send 1.<br>"
			"0 does not clear limits - use Factory reset." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR,
    .Tuya_datapoint_id 		 			= MOES_SHADES_DRIVE_MOTOR_SET_BOTTOM_LIMIT_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Set bottom limit",
    .Tuya_datapoint_description = 
			"Saves the current position as the bottom limit.<br>"
			"Move the blind to the bottom first, then send 1.<br>"
			"0 does not clear limits - use Factory reset." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR,
    .Tuya_datapoint_id 		 			= MOES_SHADES_DRIVE_MOTOR_STATE_FACTORY_RESET_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_BOOL,
    .Tuya_datapoint_name 	 			= "Factory reset",
    .Tuya_datapoint_description = 
			"Send 1 to factory reset the motor.<br>"
			"Clears upper and bottom limits." },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR,
    .Tuya_datapoint_id 		 			= MOES_SHADES_DRIVE_MOTOR_STATE_MOTOR_DIRECTION_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Motor direction",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => normal, 1 => reversed" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR,
    .Tuya_datapoint_id 		 			= MOES_SHADES_DRIVE_MOTOR_STATE_OPENING_MODE_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_ENUM,
    .Tuya_datapoint_name 	 			= "Opening mode",
    .Tuya_datapoint_description = 
			"Enter numeric value:<br>"
			"0 => tilt, 1 => lift" },

	{ .z2s_device_desc_id 	 			= Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR,
    .Tuya_datapoint_id 		 			= MOES_SHADES_DRIVE_MOTOR_SET_MOTOR_SPEED_DP,
    .Tuya_datapoint_type 				= TUYA_DP_TYPE_VALUE,
    .Tuya_datapoint_name 	 			= "Motor speed",
    .Tuya_datapoint_description = 
			"Enter numeric value between 0 and 255 [rpm]." }

};

#endif //WEB_GUI_TEMPLATES_H_


