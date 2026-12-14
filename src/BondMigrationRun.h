/**
 * @file BondMigrationRun.h
 * @brief Carries out the one-time move from per-slot bond backups to one
 * NimBLE store (docs/adr/0003), as BondMigration plans it. Removed once the
 * board has migrated.
 */

#ifndef BOND_MIGRATION_RUN_H
#define BOND_MIGRATION_RUN_H

#include <stdint.h>

namespace BondMigrationRun {
/**
 * @brief Migrates unless the layout is already 2. Call at boot before BLE
 * starts. Power loss at any point leaves a layout the next boot migrates
 * again from scratch.
 */
void run(uint8_t currentSlot);
} // namespace BondMigrationRun

#endif // BOND_MIGRATION_RUN_H
