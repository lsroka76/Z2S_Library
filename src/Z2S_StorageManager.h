#pragma once

/*****************************************************************************/

//legacy
#define Z2S_ZB_DEVICES_MAX_NUMBER                               0x20  

#define Z2S_DEVICES_MAX_NUMBER                                  0x40

//Supla channels
#define Z2S_CHANNELS_MAX_NUMBER                                 0x80      

//Supla channels + non-channel elements (i.e. logic gates)
#define Z2S_ELEMENTS_MAX_NUMBER                                 0x100     


#define Z2S_IR_CODES_MAX_NUMBER                                 0x100

/*****************************************************************************/

#define DEVICE_LOCAL_NAME_MAX_SIZE                              0x24
#define SUPLA_CHANNEL_NAME_MAX_SIZE                             0x20

/*****************************************************************************/

#define IR_CODE_NAME_MAX_SIZE                                   0x20
#define IR_CODE_BASE64_MAX_SIZE                                 0x300

/*****************************************************************************/

#define CHANNEL_EXTENDED_DATA_TYPE_NULL                         0x00

#define CHANNEL_EXTENDED_DATA_TYPE_EM                           0x01

#define CHANNEL_EXTENDED_DATA_TYPE_SB                           0x10
#define CHANNEL_EXTENDED_DATA_TYPE_HTTP_BINARY                  0x11

/*****************************************************************************/

#define HTTP_BINARY_URL_MAX_SIZE                                0x100

/*****************************************************************************/

inline constexpr const char Z2S_ELEMENTS_INDEX_TABLE_V2[] PROGMEM = 
  "elements_index_table.z2s";
inline constexpr const char Z2S_ELEMENTS_PREFIX_V2[] PROGMEM = 
  "element_%03d.z2s";

inline constexpr const char Z2S_ELEMENTS_INDEX_TABLE_V3[] PROGMEM = 
  "elements_index_table_v3.z2s";
inline constexpr const char Z2S_ELEMENTS_INDEX_TABLE_BACKUP_V3[] PROGMEM = 
  "elements_index_table_v3.bak";

inline constexpr const char Z2S_ELEMENTS_PREFIX_V3[] PROGMEM = 
  "element_%03d_v3.z2s";

inline constexpr const char Z2S_ELEMENTS_BACKUP_PREFIX_V3[] PROGMEM = 
  "element_%03d_v3.bak";

/*****************************************************************************/

inline constexpr const char Z2S_DEVICES_INDEX_TABLE_V3[] PROGMEM = 
  "devices_index_table_v3.z2s";
inline constexpr const char Z2S_DEVICES_INDEX_TABLE_BACKUP_V3[] PROGMEM = 
  "devices_index_table_v3.bak";

inline constexpr const char Z2S_DEVICES_PREFIX_V3[] PROGMEM = 
  "device_%03d_v3.z2s";

inline constexpr const char Z2S_DEVICES_BACKUP_PREFIX_V3[] PROGMEM = 
  "device_%03d_v3.bak";

/*****************************************************************************/

inline constexpr const char Z2S_IR_CODES_INDEX_TABLE_V1[] PROGMEM = 
  "ir_codes_index_table_v1.z2s";

inline constexpr const char Z2S_IR_CODES_INDEX_TABLE_BACKUP_V1[] PROGMEM = 
  "ir_codes_index_table_v1.bak";

inline constexpr const char Z2S_IR_CODES_PREFIX_V1[] PROGMEM = 
  "ir_code_%03d_v1.z2s";

inline constexpr const char Z2S_IR_CODES_BACKUP_PREFIX_V1[] PROGMEM = 
  "ir_code_%03d_v1.bak";

/*****************************************************************************/

inline constexpr const char Z2S_CHANNELS_EXTENDED_DATA_PREFIX_V2[] PROGMEM =
  "channel_ext_data_%03d_%02d.z2s";

/*****************************************************************************/

typedef struct z2s_zb_device_params_s {

  uint32_t record_id;
  uint32_t device_uid;
  uint32_t devices_list_idx;
  uint32_t desc_id;
  uint32_t device_gui_id;
  uint32_t reserved_0;
  uint32_t reserved_1;
  char device_local_name[DEVICE_LOCAL_NAME_MAX_SIZE];
  esp_zb_ieee_addr_t ieee_addr;
  uint16_t short_addr;
  uint8_t endpoints_count;
  uint8_t power_source;
  int8_t rssi;
  uint8_t battery_percentage;
  uint8_t battery_voltage_min;
  uint8_t battery_voltage_max;
  uint32_t last_seen_ms;
  uint32_t keep_alive_ms;
  uint32_t timeout_ms;
  uint32_t user_data_flags;
  union {
    struct {
      uint32_t user_data_1;
      uint32_t user_data_2; 
      uint64_t user_data_3;
      uint64_t user_data_4;
    };
    struct {
      uint32_t value : 24;
      uint32_t program : 8;
      uint32_t pause_time : 24;
      uint32_t cycles : 8;
    } smart_valve_data;
    struct {
      uint16_t        total_duration;
      uint16_t        irrigation_duration;
      uint16_t        pause_duration;
      uint16_t        irrgation_volume;
      uint16_t        fail_safe_duration;
      uint8_t         channel_id;
      uint8_t         program_id;
      uint8_t         unit_id;
    } smart_dual_valve_data;
    struct {
      uint32_t  last_non_on_action_ms;
    } smart_remote_data;    
  };
} __attribute__((packed)) z2s_zb_device_params_t;  //fields are padded properly anyway

static_assert(sizeof(z2s_zb_device_params_t) == 120,
  "z2s_zb_device_params_t size changed - breaks existing LittleFS device files");

/*****************************************************************************/

// light_detect_marker / light_detect_flags (z2s_device_params_t)
#define Z2S_LIGHT_DETECT_MARKER               0x4C  // 'L'
#define Z2S_LIGHT_DETECT_FLAG_CAPS_KNOWN      0x01  // ColorCapabilities read

// rgbcct_flags (z2s_device_params_t) - user options of RGB/CCT lights
#define Z2S_RGBCCT_FLAG_INVERT_CT             0x01  // swap warm <-> cold
#define Z2S_RGBCCT_FLAG_USER_CT_RANGE         0x02  // light_ct_*_mireds set
                                                    // by user, not detected
#define Z2S_RGBCCT_FLAG_DIM_STOPS_AT_MIN      0x04  // DIM actions keep 1 %,
                                                    // never switch off

typedef struct z2s_device_params_s {

  bool                valid_record;
  uint8_t             extended_data_type;
  uint8_t             local_channel_type;
  uint8_t             local_channel_func;
  uint32_t            model_id;
  esp_zb_ieee_addr_t  ieee_addr;
  uint8_t             endpoint;
  uint16_t            cluster_id;
  uint16_t            short_addr;
  uint8_t             Supla_channel;
union {
  uint8_t             Supla_secondary_channel;
  uint8_t             Supla_remote_channel;
  uint8_t             Supla_destination_channel;
};
  int32_t             Supla_channel_type;
  char                Supla_channel_name[SUPLA_CHANNEL_NAME_MAX_SIZE];
  uint32_t            Supla_channel_func;
  int8_t              sub_id;
  uint8_t             source_channel;
  uint16_t            gui_control_id;
  
  union {
    struct {
      uint32_t        user_data_1; 
      uint32_t        user_data_2;
      uint32_t        user_data_3;
      uint32_t        user_data_4; 
  
    };
    struct {
      uint32_t        fwd_energy_buffer;
      uint32_t        fwd_energy_timer;
    };
    struct {
      uint32_t        rain_intensity_treshold;
    };
    struct {
      uint32_t        rgb_color_mode;
      uint8_t         current_scene_id;
      uint8_t         rgbcct_flags;              // Z2S_RGBCCT_FLAG_*
      uint8_t         current_music_mode_id;     // GL-SPI music mode 0..5
      uint8_t         music_sensitivity;         // 1..100, 0 = default (50)
      // light capabilities reported by the device (0x0300 attributes
      // 0x400B/0x400C/0x400A) - valid only if light_detect_marker ==
      // Z2S_LIGHT_DETECT_MARKER
      uint16_t        light_ct_cool_mireds;      // ColorTempPhysicalMinMireds
      uint16_t        light_ct_warm_mireds;      // ColorTempPhysicalMaxMireds
      uint16_t        light_color_capabilities;  // ColorCapabilities
      uint8_t         light_detect_flags;        // Z2S_LIGHT_DETECT_FLAG_*
      uint8_t         light_detect_marker;
    };
    struct {
      int32_t         hvac_fixed_temperature_correction;
      uint32_t        hvac_reserved; //probably unused
    };
    struct {
      int32_t         ignore_next_msg_counter;
    };
    struct {
      int32_t         ignore_next_msg_counter;
      uint16_t        post_cmd_ping_delay_s;
    } roller_shutter_data;
    struct {
      uint32_t        value : 24;
      uint32_t        program : 8;
      uint32_t        pause_time : 24;
      uint32_t        cycles : 8;
    } smart_valve_data;
    struct {
      uint16_t        total_duration;
      uint16_t        irrigation_duration;
      uint16_t        pause_duration;
      uint16_t        irrgation_volume;
      uint16_t        fail_safe_duration;
      uint8_t         program_id;
      uint8_t         unit_id;
    } smart_dual_valve_data;
    struct {
      uint32_t        logic_value;
      uint8_t         logic_operator;
      uint8_t         logic_pins_number;
      uint8_t         logic_pins_changed : 1;
      uint8_t         last_logic_result;
      uint32_t        logic_mask;
    } local_action_handler_data;
    struct {
      uint32_t        reserved_32;
      uint32_t        button_flags;
      uint32_t        button_last_seen_ms;
      int32_t         button_last_value;
    } virtual_button_data;
    struct {
      uint32_t        reserved_32[3]; // user_data_1..3 free (GUI param 1)
      uint8_t         slot_saved : 1; // Tuya RF cloner slot holds a code
    } tuya_rf_cloner_data;
    struct {
      char            mDNS_name[12];
      uint32_t        remote_ip_address;
    } remote_channel_data;
    struct {
      uint32_t        cloud_id;
      uint8_t         forward_channel;           // valid if forward_enabled
      uint8_t         forward_enabled : 1;
      uint8_t         forward_second_source : 1; // display with 2 sources
    } suplan_remote_data;
    struct {
      int32_t         gpio_pin;
      uint32_t        high_is_on : 1;
    } local_relay_data;
    struct {
      int32_t         gpio_pin;
      uint32_t        high_is_on : 1;
    } local_hvac_data;
    struct {
      int32_t         gpio_pin;
      uint32_t        invert_logic : 1;
      uint32_t        pull_up : 1;
    } local_binary_data;
    struct {
      int8_t          trig_pin;
      int8_t          echo_pin;
      int16_t         min_in;
      int16_t         min_out;
      int16_t         max_in;
      int16_t         max_out;
    } local_hcsr04_data;
    struct {
      uint8_t         gpio_pin;
      uint8_t         sensor_address[8];
    } local_ds18b20_data;
    struct {
      uint8_t         sda_pin;
      uint8_t         scl_pin;
      int8_t          sht3x_address;
      uint8_t         wire_pins_changed : 1;
    } local_sht3x_data;
    struct {
      uint8_t         sda_pin;
      uint8_t         scl_pin;
      int8_t          sht4x_address;
      uint8_t         wire_pins_changed : 1;
    } local_sht4x_data;
    struct {
      uint8_t         sda_pin;
      uint8_t         scl_pin;
      int8_t          bh1750_address;
      uint8_t         wire_pins_changed : 1;
    } local_bh1750_data;
    struct {
      uint8_t         sda_pin;
      uint8_t         scl_pin;
      int8_t          max44009_address;
      uint8_t         wire_pins_changed : 1;
    } local_max44009_data;
    struct {
      // multi-channel I2C sensor group (BME280, BMP280, BME680, SCD4x)
      // pins, address and altitude are used by the reading channel
      // (sub_id 0) only; sensor_type is set on every channel of the group
      uint8_t         sda_pin;
      uint8_t         scl_pin;
      int8_t          i2c_address;
      uint8_t         wire_pins_changed : 1;
      int16_t         altitude_m;      // 0 = no altitude correction
      uint8_t         sensor_type;     // LOCAL_CHANNEL_TYPE_I2C_* of sub_id 0
    } local_i2c_group_data;
    struct {
      uint8_t         adc_pin;
      uint8_t         adc_attenuation;
    } local_adc_data;
    struct {
      int8_t          gpio_pin;
      uint8_t         min_duty;
      uint8_t         max_duty;
      uint8_t         resolution_bits : 4;
      uint8_t         invert_logic : 1;
      uint32_t        freq_hz;
    } local_pwm_data;
    struct {
      float           param_1; // Setpoint or T_min
      float           param_2; // Kp or T_max
      float           param_3; // Ki or Duty_min
      float           param_4; // Kd or Duty_max
    } calculated_gpm_data;
    struct {
      uint32_t        t_on_ms;
      uint32_t        t_off_ms;
      uint32_t        cycle_limit;
    } local_virtual_relay_data;
  };
  uint32_t            user_data_flags;
union {
  uint32_t            timeout_secs;
  uint32_t            timeout_ms;
  uint32_t            postponed_turn_off_ms;
};
union {
  uint32_t            keep_alive_secs;
  uint32_t            keep_alive_ms;
  uint32_t            action_trigger_hold_ms;
  uint32_t            postponed_turn_on_ms;
};
union {  
  uint32_t            refresh_secs;
  uint32_t            refresh_ms;
  uint32_t            debounce_ms;
  uint32_t            resent_secs;
  uint32_t            resent_ms;
  uint32_t            connected_thermometer_timeout_ms;
  uint32_t            auto_set_ms;
  uint32_t            auto_clear_ms;
};
union {
  struct {
    uint64_t          data_counter;
  };
  struct {
    int64_t           fwd_energy_counter;
  };
  struct {
    char              extended_data_counter[8];
  };
  struct {
    uint32_t          last_temperature_measurement;//TEMP*100
  };
  struct {
    double            initial_gpm_value;
  };
  struct {
    int8_t            calculated_gpm_failsafe_duty;
    uint8_t           calculated_gpm_flags;
    uint16_t          calculated_gpm_reserved_16;
    uint32_t          calculated_gpm_reserved_32;
  };
};
  uint8_t             Zb_device_id;
  uint8_t             local_group_id;   // was reserved_7 (always 0 before):
                                        // 0 = none, 0xF0..0xFF = Supla
                                        // subdevice id of a local sensor group
  uint8_t             reserved_8;
  uint8_t             reserved_9;
} z2s_device_params_t;

static_assert(sizeof(z2s_device_params_t) == 120,
  "z2s_device_params_t size changed - breaks existing LittleFS element files");

/*****************************************************************************/

typedef struct z2s_ir_code_s {
  uint32_t flags;              
  uint32_t reserved;
  char     ir_code_name[IR_CODE_NAME_MAX_SIZE];
  char     ir_code_base64[IR_CODE_BASE64_MAX_SIZE];
} __attribute__((packed)) z2s_ir_code_t;

/*****************************************************************************/

typedef struct channel_extended_data_em_s {

  esp_zb_ieee_addr_t  ieee_addr;
  uint64_t            total_forward_active_energy_counter[3];
  uint64_t            total_reverse_active_energy_counter[3];
  uint64_t            total_forward_reactive_energy_counter[3];
  uint64_t            total_reverse_reactive_energy_counter[3];
  uint64_t            total_forward_active_energy_balanced_counter;
  uint64_t            total_reverse_active_energy_balanced_counter;
} __attribute__ ((packed)) channel_extended_data_em_t;

/*****************************************************************************/

typedef struct channel_extended_data_sb_s {

  uint8_t  device_id;
  uint16_t device_flags; //???
  char     ble_mac_address[13]; 
  uint32_t token_size; //not used
  char     token[128];
  uint16_t json_payload_size;
  uint16_t json_payload_2_size;
  char     json_payload[256];
  char     json_payload_2[256];
} __attribute__ ((packed)) channel_extended_data_sb_t;

/*****************************************************************************/

typedef struct channel_extended_data_http_binary_s {
  uint32_t flags;
  char     url[HTTP_BINARY_URL_MAX_SIZE];
} __attribute__ ((packed)) channel_extended_data_http_binary_t;

/*****************************************************************************/

bool checkIndexTablePosition(uint8_t *index_table, uint16_t index_position, 
  uint16_t max_index);
bool setIndexTablePosition(uint8_t *index_table, uint16_t index_position, 
  uint16_t max_index);
bool clearIndexTablePosition(uint8_t *index_table, uint16_t index_position, 
  uint16_t max_index);

bool Z2S_loadIndexTable(
  uint8_t *index_table, size_t table_size, const char *file_name, 
  bool use_new_format = false, const char *backup_file_name = nullptr);
bool Z2S_saveIndexTable(
  uint8_t *index_table, size_t table_size, const char *file_name, 
  bool use_new_format = false, const char *backup_file_name = nullptr);

uint16_t Z2S_getIndexTableEntriesNumber(
  uint8_t *index_table, uint16_t max_index);
int16_t Z2S_getIndexTablePositionCounter(
  uint8_t *index_table, uint16_t index_position, uint16_t max_index);
int16_t Z2S_getIndexTableCounterPosition(
  uint8_t *index_table, uint16_t counter, uint16_t max_index);

int16_t Z2S_findFreeEntryIndex(uint8_t *index_table, uint16_t max_index);
int16_t Z2S_findNextIndexPosition(
  uint8_t *index_table, uint16_t index_position, uint16_t max_index);
int16_t Z2S_findPrevIndexPosition(
  uint8_t *index_table, uint16_t index_position, uint16_t max_index);

bool Z2S_saveObject(
  uint16_t object_index, const char *file_name_prefix, uint8_t *object_data, 
  size_t object_size, bool use_new_format = false, 
  const char *backup_file_name = nullptr);

bool Z2S_loadObject(
  uint16_t object_index, const char *file_name_prefix, uint8_t *object_data, 
  size_t object_size, bool use_new_format = false, 
  const char *backup_file_name_prefix = nullptr);

bool Z2S_removeObject(uint16_t object_index, const char *file_name_prefix, 
  const char *backup_file_name_prefix = nullptr);

/*****************************************************************************/

template <typename T, uint16_t MAX_ITEMS>
class Z2S_StorageManager {
  static_assert((MAX_ITEMS % 8) == 0, "MAX_ITEMS must be a multiple of 8");

private:
  
  uint8_t index_table[MAX_ITEMS / 8] = {}; 
  const char* index_file;
  const char* index_backup;
  const char* obj_prefix;
  const char* obj_backup_prefix;
  bool index_dirty = false;

public:
  
  Z2S_StorageManager(
    const char* idx_file, const char* idx_bak, const char* o_pref, 
    const char* o_bak_pref) : index_file(idx_file), index_backup(idx_bak), 
      obj_prefix(o_pref), obj_backup_prefix(o_bak_pref) {}

  bool checkPosition(uint16_t index) {
    
    return checkIndexTablePosition(index_table, index, MAX_ITEMS);
  }

  bool setPosition(uint16_t index) {
    
    if (index >= MAX_ITEMS) return false;
    if (!checkPosition(index)) {
      index_dirty = true;
    }
    return setIndexTablePosition(index_table, index, MAX_ITEMS);
  }

  bool clearPosition(uint16_t index) {
    
    if (index >= MAX_ITEMS) return false;
    if (checkPosition(index)) {
      index_dirty = true;
    }
    return clearIndexTablePosition(index_table, index, MAX_ITEMS);
  }

  bool loadIndexTable(bool use_new_format = true) {
    
    bool ok = Z2S_loadIndexTable(
      index_table, sizeof(index_table), index_file, 
      use_new_format, index_backup);
    if (ok) {
      index_dirty = false;
    }
    return ok;
  }

  bool saveIndexTable(bool use_new_format = true) {
    
    bool ok = Z2S_saveIndexTable(
      index_table, sizeof(index_table), index_file, 
      use_new_format, index_backup);
    if (ok) {
      index_dirty = false;
    }
    return ok;
  }

  uint16_t getCount() {
    
    return Z2S_getIndexTableEntriesNumber(index_table, MAX_ITEMS);
  }

  int16_t getCounter(uint16_t index) {
    return Z2S_getIndexTablePositionCounter(index_table, index, MAX_ITEMS);
  }

  int16_t getPosition(uint16_t counter) {
    return Z2S_getIndexTableCounterPosition(index_table, counter, MAX_ITEMS);
  }

  int16_t findFreeIndex(uint16_t limit = MAX_ITEMS) {
    
    return Z2S_findFreeEntryIndex(index_table, limit);
  }

  int16_t findNext(uint16_t index) {
    
    return Z2S_findNextIndexPosition(index_table, index, MAX_ITEMS);
  }

  int16_t findPrev(uint16_t index) {
    
    return Z2S_findPrevIndexPosition(index_table, index, MAX_ITEMS);
  }

  bool save(uint16_t index, T& item, bool use_new_format = true) {
    
    if (index >= MAX_ITEMS) return false;
    
    if (Z2S_saveObject(index, obj_prefix, (uint8_t*)&item, sizeof(T), 
          use_new_format, obj_backup_prefix)) {
      if (!checkPosition(index) || index_dirty) {
        setPosition(index);
        return saveIndexTable(use_new_format);
      }
      return true;
    }
    return false;
  }

  bool load(uint16_t index, T& item, bool use_new_format = true) {
    
    if (index >= MAX_ITEMS) return false;

    return Z2S_loadObject(index, obj_prefix, (uint8_t*)&item, sizeof(T), 
      use_new_format, obj_backup_prefix);
  }

  bool remove(uint16_t index) {
    
    if (index >= MAX_ITEMS) return false;
    
    if (Z2S_removeObject(index, obj_prefix, obj_backup_prefix)) {
      if (checkPosition(index) || index_dirty) {
        clearPosition(index);
        return saveIndexTable();
      }
      return true;
    }
    return false;
  }
};

/*****************************************************************************/

inline Z2S_StorageManager<z2s_device_params_t, Z2S_ELEMENTS_MAX_NUMBER> 
  elementsStorage(
    Z2S_ELEMENTS_INDEX_TABLE_V3, 
    Z2S_ELEMENTS_INDEX_TABLE_BACKUP_V3,
    Z2S_ELEMENTS_PREFIX_V3, 
    Z2S_ELEMENTS_BACKUP_PREFIX_V3
  );

/*****************************************************************************/

inline Z2S_StorageManager<z2s_zb_device_params_t, Z2S_DEVICES_MAX_NUMBER> 
  devicesStorage(
    Z2S_DEVICES_INDEX_TABLE_V3, 
    Z2S_DEVICES_INDEX_TABLE_BACKUP_V3,
    Z2S_DEVICES_PREFIX_V3, 
    Z2S_DEVICES_BACKUP_PREFIX_V3
  );

/*****************************************************************************/

inline Z2S_StorageManager<z2s_ir_code_t, Z2S_IR_CODES_MAX_NUMBER> 
  irCodesStorage(
    Z2S_IR_CODES_INDEX_TABLE_V1, 
    Z2S_IR_CODES_INDEX_TABLE_BACKUP_V1,
    Z2S_IR_CODES_PREFIX_V1, 
    Z2S_IR_CODES_BACKUP_PREFIX_V1
  );