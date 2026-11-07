-- MistLand L01B. MySQL/MariaDB inventory schema v1.
-- Not automatically executed. Never run legacy DROP TABLE dumps on new DB.
CREATE TABLE IF NOT EXISTS mistland_item_definition (
  definition_id INT UNSIGNED NOT NULL,
  item_kind TINYINT UNSIGNED NOT NULL,
  max_stack INT UNSIGNED NOT NULL,
  allow_storage TINYINT(1) NOT NULL,
  allow_split TINYINT(1) NOT NULL,
  PRIMARY KEY (definition_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- role_id comes from authenticated character/session lookup only.
CREATE TABLE IF NOT EXISTS mistland_inventory_owner (
  role_id BIGINT UNSIGNED NOT NULL,
  schema_version SMALLINT UNSIGNED NOT NULL DEFAULT 1,
  revision BIGINT UNSIGNED NOT NULL DEFAULT 0,
  bag_capacity SMALLINT UNSIGNED NOT NULL,
  bag_unlocked SMALLINT UNSIGNED NOT NULL,
  storage_capacity SMALLINT UNSIGNED NOT NULL,
  storage_unlocked SMALLINT UNSIGNED NOT NULL,
  is_locked TINYINT(1) NOT NULL DEFAULT 0,
  updated_at TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6)
    ON UPDATE CURRENT_TIMESTAMP(6),
  PRIMARY KEY (role_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- instance_id = 32 lowercase hex digits; unique across ALL roles.
CREATE TABLE IF NOT EXISTS mistland_item_instance (
  instance_id CHAR(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  role_id BIGINT UNSIGNED NOT NULL,
  container_type TINYINT UNSIGNED NOT NULL,
  slot_index SMALLINT UNSIGNED NOT NULL,
  definition_id INT UNSIGNED NOT NULL,
  quantity INT UNSIGNED NOT NULL,
  is_bound TINYINT(1) NOT NULL DEFAULT 0,
  expires_at_unix BIGINT NOT NULL DEFAULT 0,
  allocated_price BIGINT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (instance_id),
  UNIQUE KEY ux_role_container_slot (role_id, container_type, slot_index),
  KEY idx_inventory_role (role_id),
  KEY idx_item_definition (definition_id),
  CONSTRAINT fk_item_inventory_owner FOREIGN KEY (role_id)
    REFERENCES mistland_inventory_owner (role_id),
  CONSTRAINT fk_item_definition FOREIGN KEY (definition_id)
    REFERENCES mistland_item_definition (definition_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Equipment rows are absent for normal consumable/material stacks.
CREATE TABLE IF NOT EXISTS mistland_equipment_instance (
  instance_id CHAR(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  rarity SMALLINT UNSIGNED NOT NULL,
  is_identified TINYINT(1) NOT NULL,
  upgrade_level SMALLINT UNSIGNED NOT NULL,
  PRIMARY KEY (instance_id),
  CONSTRAINT fk_equip_instance FOREIGN KEY (instance_id)
    REFERENCES mistland_item_instance (instance_id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS mistland_equipment_affix (
  instance_id CHAR(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  affix_index TINYINT UNSIGNED NOT NULL,
  affix_type_id INT UNSIGNED NOT NULL,
  affix_value INT NOT NULL,
  PRIMARY KEY (instance_id, affix_index),
  CONSTRAINT fk_affix_equipment FOREIGN KEY (instance_id)
    REFERENCES mistland_equipment_instance (instance_id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Deduplication ledger committed atomically with item row changes.
CREATE TABLE IF NOT EXISTS mistland_inventory_operation (
  role_id BIGINT UNSIGNED NOT NULL,
  operation_id CHAR(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  operation_kind SMALLINT UNSIGNED NOT NULL,
  request_sha256 BINARY(32) NOT NULL,
  revision_before BIGINT UNSIGNED NOT NULL,
  revision_after BIGINT UNSIGNED NOT NULL,
  committed_at TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
  PRIMARY KEY (role_id, operation_id),
  KEY idx_inventory_op_time (role_id, committed_at),
  CONSTRAINT fk_inventory_op_owner FOREIGN KEY (role_id)
    REFERENCES mistland_inventory_owner (role_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
