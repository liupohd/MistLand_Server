-- MistLand gameplay C09: characters for real accounts.
-- Independent of mistland_auth, and in the same gameplay schema as inventory.
-- Apply in phpMyAdmin once. This file does not delete existing items/accounts.
CREATE DATABASE IF NOT EXISTS mistland
  CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE mistland;

-- Server-owned entitlement: 4 free slots, up to 3 separately granted VIP.
-- The public creation API cannot set vip_slots_unlocked.
CREATE TABLE IF NOT EXISTS mistland_character_slots (
  account_id BIGINT UNSIGNED NOT NULL,
  vip_slots_unlocked TINYINT UNSIGNED NOT NULL DEFAULT 0,
  created_at TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
  PRIMARY KEY(account_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS mistland_character (
  role_id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
  account_id BIGINT UNSIGNED NOT NULL,
  slot_index TINYINT UNSIGNED NOT NULL,
  name VARCHAR(24) CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci NOT NULL,
  class_id TINYINT UNSIGNED NOT NULL DEFAULT 0,
  body_type TINYINT UNSIGNED NOT NULL DEFAULT 1,
  level SMALLINT UNSIGNED NOT NULL DEFAULT 1,
  -- C44 MetaHuman appearance is frozen. Field reserved for future versioned data.
  appearance_json JSON NULL,
  created_at TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
  last_played_at TIMESTAMP(6) NULL,
  PRIMARY KEY (role_id),
  UNIQUE KEY ux_character_account_slot (account_id, slot_index),
  UNIQUE KEY ux_character_name (name),
  KEY idx_character_account (account_id),
  CONSTRAINT fk_character_slots FOREIGN KEY (account_id)
    REFERENCES mistland_character_slots(account_id) ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
