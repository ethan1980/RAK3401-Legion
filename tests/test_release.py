"""Guard release validation in scripts/prepare_release.py.

Public releases must contain the Legion firmware from the current build commit,
both flashing formats, source and checksums. These cases guard publishing a
baseline artifact, an artifact from another commit, or an incomplete or damaged
download as a ready-to-flash release.
"""

import hashlib
import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
spec = importlib.util.spec_from_file_location(
    "prepare_release", ROOT / "scripts/prepare_release.py"
)
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


class ReleaseValidationTests(unittest.TestCase):
    def setUp(self):
        self.sandbox = tempfile.TemporaryDirectory()
        self.directory = Path(self.sandbox.name)
        self.commit = "a" * 40
        self.manifest = {
            "overlay_commit": self.commit,
            "commit": "b" * 40,
            "target": "legion",
            "environment": "rak3401-legion",
            "legion_version": "0.1.0",
            "meshtastic_version": "2.8.2",
            "advertised_firmware_version": "2.8.2.Legion0.1.0",
        }
        self.uf2 = self.directory / "firmware-rak3401-legion-2.8.2.04cb888.uf2"
        self.ota = self.directory / "firmware-rak3401-legion-2.8.2.04cb888-ota.zip"
        self.uf2.write_bytes(b"firmware fixture")
        self.ota.write_bytes(b"OTA fixture")
        (self.directory / "corresponding-source.tar.gz").write_bytes(b"source fixture")
        self.write_manifest()

    def tearDown(self):
        self.sandbox.cleanup()

    def checksums(self):
        entries = sorted(p for p in self.directory.iterdir() if p.name != "SHA256SUMS")
        (self.directory / "SHA256SUMS").write_text(
            "".join(
                f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n"
                for p in entries
            )
        )

    def write_manifest(self):
        (self.directory / "legion-build.json").write_text(json.dumps(self.manifest))
        self.checksums()

    def test_valid_release_identifies_commit_and_flashing_files(self):
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.1.0-aaaaaaa")
        self.assertIn(self.uf2.name, metadata["notes"])
        self.assertIn(self.ota.name, metadata["notes"])

    def test_artifact_from_another_commit_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "different commit"):
            release.prepare_release(self.directory, "c" * 40)

    def test_baseline_artifact_is_rejected(self):
        self.manifest["target"] = "baseline"
        self.write_manifest()
        with self.assertRaisesRegex(ValueError, "Only the Legion"):
            release.prepare_release(self.directory, self.commit)

    def test_damaged_firmware_is_rejected(self):
        self.uf2.write_bytes(b"damaged firmware")
        with self.assertRaisesRegex(ValueError, "Checksum mismatch"):
            release.prepare_release(self.directory, self.commit)

    def test_missing_ota_package_is_rejected(self):
        self.ota.unlink()
        self.checksums()
        with self.assertRaisesRegex(ValueError, "one OTA ZIP"):
            release.prepare_release(self.directory, self.commit)

    def test_extra_unchecked_asset_is_rejected(self):
        (self.directory / "unexpected.txt").write_text("not in the build manifest")
        with self.assertRaisesRegex(ValueError, "Every release asset"):
            release.prepare_release(self.directory, self.commit)

    def test_v020_requires_feature_manifest(self):
        self.manifest["legion_version"] = "0.2.0"
        self.manifest["advertised_firmware_version"] = "2.8.2.Legion0.2.0"
        self.write_manifest()
        with self.assertRaisesRegex(ValueError, "all declared firmware features"):
            release.prepare_release(self.directory, self.commit)

    def test_v020_notes_describe_enabled_features(self):
        self.manifest.update(
            legion_version="0.2.0",
            advertised_firmware_version="2.8.2.Legion0.2.0",
            bulk_spi=True,
            energy_recovery=True,
            flash_write_deduplication=True,
            flash_readback_crc32=True,
        )
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.2.0-aaaaaaa")
        self.assertIn("3.50 V", metadata["notes"])
        self.assertIn("CRC32", metadata["notes"])

    def v030_manifest(self):
        self.manifest.update(
            legion_version="0.3.0",
            advertised_firmware_version="2.8.2.Legion0.3.0",
            bulk_spi=True,
            energy_recovery=True,
            flash_write_deduplication=True,
            flash_readback_crc32=True,
            spi_hz=8000000,
            private_telemetry=True,
            telemetry_channel="LegionRF",
            telemetry_cooldown_seconds=60,
            telemetry_automatic_reports=False,
        )

    def test_v030_notes_explain_channel_commands_and_clock(self):
        self.v030_manifest()
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.3.0-aaaaaaa")
        for term in (
            "8 MHz",
            "LegionRF",
            "/telemetry",
            "SECONDARY",
            "PSK",
            "COMMANDS.md",
            "60 seconds",
            "2.8.2.Legion0.3.0",
        ):
            self.assertIn(term, metadata["notes"])

    def test_v030_rejects_wrong_spi_or_missing_private_command_feature(self):
        for field, value in (
            ("spi_hz", 4000000),
            ("private_telemetry", False),
            ("telemetry_channel", "Primary"),
            ("telemetry_cooldown_seconds", 0),
            ("telemetry_automatic_reports", True),
        ):
            with self.subTest(field=field):
                self.v030_manifest()
                self.manifest[field] = value
                self.write_manifest()
                with self.assertRaisesRegex(ValueError, "8 MHz SPI and private"):
                    release.prepare_release(self.directory, self.commit)

    def test_missing_stale_or_truncated_firmware_identification_is_rejected(self):
        for version in (None, "2.8.2.04cb888", "2.8.2.Legion0.2.0", "2.8.2.Legion0.3"):
            with self.subTest(version=version):
                self.v030_manifest()
                self.manifest["advertised_firmware_version"] = version
                self.write_manifest()
                with self.assertRaisesRegex(ValueError, "Advertised firmware version"):
                    release.prepare_release(self.directory, self.commit)

    def v035_manifest(self):
        self.v030_manifest()
        self.manifest.update(
            legion_version="0.3.5",
            advertised_firmware_version="2.8.2.Legion0.3.5",
            ble_dfu_validation={
                "method": "compiled-cortex-m4-emulation",
                "callback_routes_to_ota_reset": True,
                "reset_requested": True,
                "gpregret": "0xa8",
                "task_stack_preserved": True,
                "softdevice_disable_stubbed": True,
                "hardware_tested": False,
            },
        )

    def test_v035_requires_compiled_safe_dfu_reset(self):
        for field, value in (
            ("callback_routes_to_ota_reset", False),
            ("reset_requested", False),
            ("gpregret", "0xb1"),
            ("task_stack_preserved", False),
            ("softdevice_disable_stubbed", False),
            ("method", "source-only"),
        ):
            with self.subTest(field=field):
                self.v035_manifest()
                self.manifest["ble_dfu_validation"][field] = value
                self.write_manifest()
                with self.assertRaisesRegex(ValueError, "verified compiled BLE DFU"):
                    release.prepare_release(self.directory, self.commit)

    def v040_manifest(self):
        self.v035_manifest()
        self.manifest.update(
            legion_version="0.4.0",
            advertised_firmware_version="2.8.2.Legion0.4.0",
            manual_recovery=True,
            recovery_automatic_snapshot=False,
            update_validation={
                "application_only": True,
                "elf_ota_uf2_match": True,
                "reserve_start": "0xe8000",
                "reserve_end": "0xea000",
                "image_margin_bytes": 50000,
            },
        )

    def test_v040_requires_dfu_and_rescue_boundaries(self):
        for field in ("ble_dfu_validation", "update_validation", "manual_recovery"):
            with self.subTest(field=field):
                self.v040_manifest()
                self.manifest.pop(field)
                self.write_manifest()
                with self.assertRaises(ValueError):
                    release.prepare_release(self.directory, self.commit)

    def test_v040_notes_explain_manual_backup_and_preserved_ota(self):
        self.v040_manifest()
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.4.0-aaaaaaa")
        for term in (
            "/backup",
            "RECOVERY.md",
            "0xE8000",
            "0.3.5",
            "No automatic snapshot",
            "2.8.2.Legion0.4.0",
        ):
            self.assertIn(term, metadata["notes"])

    def test_v035_notes_require_usb_recovery_and_distinguish_hardware_validation(self):
        self.v035_manifest()
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.3.5-aaaaaaa")
        for text in (
            "USB recovery",
            "UF2",
            "0xA8",
            "physical BLE",
            "0.2.0 and 0.3.0",
            "8 MHz",
            "LegionRF",
        ):
            self.assertIn(text, metadata["notes"])

    def v041_manifest(self):
        self.v040_manifest()
        self.manifest.update(
            legion_version="0.4.1",
            advertised_firmware_version="2.8.2.Legion0.4.1",
            release_stage="dfu-candidate-hardware-unverified",
            source_tree_dirty=False,
        )
        self.manifest["ble_dfu_validation"].update(
            registration_emulated=True,
            ada_callback_dispatch=False,
            main_loop_handoff=True,
            write_authorization_enabled=True,
            dfu_dispatch_emulated=True,
        )

    def test_v041_requires_direct_registration_and_preserved_rescue_checks(self):
        for field, value in (
            ("registration_emulated", False),
            ("ada_callback_dispatch", True),
            ("main_loop_handoff", False),
            ("write_authorization_enabled", False),
            ("dfu_dispatch_emulated", False),
        ):
            with self.subTest(field=field):
                self.v041_manifest()
                self.manifest["ble_dfu_validation"][field] = value
                self.write_manifest()
                with self.assertRaisesRegex(ValueError, "immediate DFU"):
                    release.prepare_release(self.directory, self.commit)
        self.v041_manifest()
        self.manifest.pop("update_validation")
        self.write_manifest()
        with self.assertRaisesRegex(ValueError, "verified update boundaries"):
            release.prepare_release(self.directory, self.commit)

    def test_v041_notes_are_usb_first_and_do_not_claim_hardware_success(self):
        self.v041_manifest()
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        for term in (
            "candidate",
            "Install over USB first",
            "hardware OTA unverified",
            "DFU.md",
            "0.4.0 manual rescue",
            "2.8.2.Legion0.4.1",
        ):
            self.assertIn(term, result["notes"])

    def test_uncommitted_candidate_cannot_be_published_as_a_clean_commit(self):
        self.v041_manifest()
        self.manifest["source_tree_dirty"] = True
        self.write_manifest()
        with self.assertRaisesRegex(ValueError, "Commit the candidate sources"):
            release.prepare_release(self.directory, self.commit)

    def test_v042_requires_the_write_parameter_contract_check(self):
        self.v041_manifest()
        self.manifest.update(
            legion_version="0.4.2", advertised_firmware_version="2.8.2.Legion0.4.2"
        )
        self.write_manifest()
        with self.assertRaisesRegex(ValueError, "checked DFU write authorization"):
            release.prepare_release(self.directory, self.commit)
        self.manifest["ble_dfu_validation"][
            "write_authorization_contract_checked"
        ] = True
        self.write_manifest()
        notes = release.prepare_release(self.directory, self.commit)["notes"]
        for term in ("manual rescue backup", "2.8.2.Legion0.4.2"):
            self.assertIn(term, notes)

    def test_v042_requires_explicit_clean_provenance(self):
        self.v041_manifest()
        self.manifest.update(
            legion_version="0.4.2", advertised_firmware_version="2.8.2.Legion0.4.2"
        )
        self.manifest.pop("source_tree_dirty")
        self.write_manifest()
        with self.assertRaisesRegex(ValueError, "explicitly clean"):
            release.prepare_release(self.directory, self.commit)

    def v050_manifest(self):
        self.v041_manifest()
        self.manifest.update(
            legion_version="0.5.0",
            advertised_firmware_version="2.8.2.Legion0.5.0",
            release_stage="experimental",
            remote_control=True,
            control_commands=[
                "msg",
                "reboot",
                "zerohop",
                "ignore",
                "unignore",
                "ignorelist",
            ],
            control_text_limit_bytes=199,
            control_cooldown_seconds=5,
            reg1_dcdc=True,
            dcdc_validation={
                "method": "compiled-arm-call-inspection",
                "reg1_svc": "0x3f",
                "enable_argument": 1,
                "bluetooth_setup_calls_enable": True,
                "hardware_tested": False,
            },
        )
        self.manifest["ble_dfu_validation"][
            "write_authorization_contract_checked"
        ] = True

    def test_v050_requires_commands_reg1_and_preserved_safeguards(self):
        for field in (
            "remote_control",
            "control_commands",
            "control_text_limit_bytes",
            "control_cooldown_seconds",
            "reg1_dcdc",
            "dcdc_validation",
        ):
            with self.subTest(field=field):
                self.v050_manifest()
                self.manifest.pop(field)
                self.write_manifest()
                with self.assertRaisesRegex(
                    ValueError, "remote commands and checked REG1"
                ):
                    release.prepare_release(self.directory, self.commit)
        for field in (
            "ble_dfu_validation",
            "update_validation",
            "manual_recovery",
            "private_telemetry",
            "bulk_spi",
            "source_tree_dirty",
        ):
            with self.subTest(field=field):
                self.v050_manifest()
                self.manifest.pop(field)
                self.write_manifest()
                with self.assertRaises(ValueError):
                    release.prepare_release(self.directory, self.commit)

    def test_v050_notes_describe_new_scope_and_unmeasured_savings(self):
        self.v050_manifest()
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.5.0-aaaaaaa")
        for term in (
            "/msg",
            "/reboot",
            "/zerohop",
            "/ignore",
            "/unignore",
            "/ignorelist",
            "REG1",
            "15 minutes",
            "have not been measured",
            "pending",
        ):
            self.assertIn(term, metadata["notes"])
        for term in ("owner reports", "bootloader", "DFU", "OTA", "Message delivered"):
            self.assertNotIn(term, metadata["notes"])

    def test_v050_rejects_wrong_regulator_api_or_enable_argument(self):
        for field, value in (
            ("reg1_svc", "0x0"),
            ("enable_argument", 0),
            ("bluetooth_setup_calls_enable", False),
        ):
            with self.subTest(field=field):
                self.v050_manifest()
                self.manifest["dcdc_validation"][field] = value
                self.write_manifest()
                with self.assertRaisesRegex(ValueError, "checked REG1"):
                    release.prepare_release(self.directory, self.commit)

    def test_v051_release_keeps_validation_and_reports_new_battery_policy(self):
        self.v050_manifest()
        self.manifest.update(
            legion_version="0.5.1", advertised_firmware_version="2.8.2.Legion0.5.1"
        )
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.5.1-aaaaaaa")
        for term in (
            "eight consecutive",
            "20 seconds",
            "3.50 V",
            "erase.uf2",
            "not verified",
        ):
            self.assertIn(term, metadata["notes"])
        self.manifest["reg1_dcdc"] = False
        self.write_manifest()
        with self.assertRaises(ValueError):
            release.prepare_release(self.directory, self.commit)

    def alpha_manifest(self):
        self.v050_manifest()
        self.manifest.update(
            legion_version="0.6.0-alpha.1",
            advertised_firmware_version="2.8.2.LGN0.6.0a1",
            release_stage="alpha",
            control_commands=[
                "msg",
                "reboot",
                "zerohop",
                "ignore",
                "unignore",
                "ignorelist",
                "trace",
                "boot",
                "apc",
            ],
            apc_candidate_stage="S1",
            apc_modes=["off", "observe", "shadow", "on"],
            apc_boot_mode="off",
        )
        for field in (
            "cc310_packet_sha256",
            "cc310_ack_hmac_sha256",
            "cc310_software_fallback",
            "boot_diagnostics",
            "backup_freshness_status",
            "apc_battery_conservation",
        ):
            self.manifest[field] = True
        for field in (
            "apc_persistent_settings",
            "apc_adaptive_rf_power",
            "apc_hardware_tested",
            "boot_diagnostics_flash_writes",
            "backup_freshness_flash_writes",
            "hardware_tested",
            "ota_hardware_tested",
            "energy_savings_measured",
            "trace_hardware_tested",
            "cc310_hardware_measured",
            "boot_diagnostics_hardware_tested",
            "backup_freshness_hardware_tested",
        ):
            self.manifest[field] = False

    def test_alpha_release_is_identified_and_describes_pending_hardware_validation(
        self,
    ):
        self.alpha_manifest()
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertEqual(metadata["tag"], "legion-v0.6.0-alpha.1-aaaaaaa")
        self.assertTrue(metadata["prerelease"])
        self.assertIn("0.6.0-alpha.1", metadata["title"])
        for term in (
            "alpha",
            "/apc",
            "/trace",
            "/boot",
            "freshness",
            "OFF",
            "nominal",
            "pending",
        ):
            self.assertIn(term, metadata["notes"])

    def test_alpha_retains_all_existing_software_release_safeguards(self):
        for field in (
            "source_tree_dirty",
            "bulk_spi",
            "private_telemetry",
            "ble_dfu_validation",
            "manual_recovery",
            "update_validation",
            "reg1_dcdc",
            "control_commands",
        ):
            with self.subTest(field=field):
                self.alpha_manifest()
                self.manifest.pop(field)
                self.write_manifest()
                with self.assertRaises(ValueError):
                    release.prepare_release(self.directory, self.commit)

    def test_alpha_rejects_wrong_stage_old_base_or_misrepresented_apc_scope(self):
        for field, value in (
            ("release_stage", "experimental"),
            ("commit", "04cb8885118b959a9f538cd5881bd7d595758911"),
            ("commit", "e039e34"),
            ("cc310_software_fallback", False),
            ("backup_freshness_status", None),
            ("apc_boot_mode", "on"),
            ("apc_modes", ["off", "on"]),
            ("apc_persistent_settings", True),
            ("apc_adaptive_rf_power", True),
            ("apc_hardware_tested", True),
            ("hardware_tested", True),
            ("energy_savings_measured", True),
        ):
            with self.subTest(field=field):
                self.alpha_manifest()
                self.manifest[field] = value
                self.write_manifest()
                with self.assertRaisesRegex(ValueError, "Alpha version|0.6.0 alpha"):
                    release.prepare_release(self.directory, self.commit)

    def stable_manifest(self):
        self.alpha_manifest()
        self.manifest.update(
            legion_version="0.6.1",
            advertised_firmware_version="2.8.2.Legion0.6.1",
            release_stage="stable",
            components_diagnostics=True,
            ignore_executor_required=True,
            remote_channel_edits_verified=True,
            remote_channel_edits_disarm_apc=True,
            remote_channel_edits_replace_backup=False,
            remote_channel_psk_format="canonical-base64-1-16-32-bytes",
            mesh_beacon_channel_edit_guard=True,
            createch_debug_psk_redacted=True,
            daily_status=True,
            daily_status_interval_seconds=86400,
            daily_status_window_seconds=900,
            daily_status_retry_seconds=60,
            daily_status_first_report="24h-from-boot",
            daily_status_persistent_schedule=False,
            apc_hardware_tested=True,
            hardware_tested=True,
            ota_hardware_tested=True,
        )
        self.manifest["control_commands"] += ["components", "createch", "deletech"]

    def test_stable_release_has_current_notes_without_pending_test_text(self):
        self.stable_manifest()
        self.write_manifest()
        metadata = release.prepare_release(self.directory, self.commit)
        self.assertFalse(metadata["prerelease"])
        self.assertEqual(metadata["tag"], "legion-v0.6.1-aaaaaaa")
        for term in (
            "/components",
            "/createch",
            "/deletech",
            "/ignore !nodeid !peerid",
            "24 hours",
            "2.8.2.Legion0.6.1",
        ):
            self.assertIn(term, metadata["notes"])
        self.assertNotIn("pending", metadata["notes"].lower())
        self.assertNotIn("not yet", metadata["notes"].lower())
        self.assertNotIn("experimental firmware", metadata["notes"].lower())

    def test_stable_release_requires_the_new_controls_and_retains_safeguards(self):
        for field, value in (
            ("release_stage", "candidate"),
            ("ignore_executor_required", False),
            ("components_diagnostics", False),
            ("remote_channel_edits_verified", False),
            ("remote_channel_edits_disarm_apc", False),
            ("remote_channel_edits_replace_backup", True),
            ("remote_channel_psk_format", "password"),
            ("daily_status_interval_seconds", 60),
            ("daily_status_first_report", "immediate"),
            ("daily_status_persistent_schedule", True),
            ("apc_adaptive_rf_power", True),
        ):
            with self.subTest(field=field):
                self.stable_manifest()
                self.manifest[field] = value
                self.write_manifest()
                with self.assertRaises(ValueError):
                    release.prepare_release(self.directory, self.commit)

    def traffic_manifest(self):
        self.stable_manifest()
        self.manifest.update(
            legion_version="0.6.5",
            advertised_firmware_version="2.8.2.Legion0.6.5",
            commit="d5f16191ca28b01b5024f590f04a67f25d66f1b1",
            apc_candidate_stage="S2",
            apc_adaptive_rf_power=True,
            apc_rf_minimum_dbm=21,
            antispam=True,
            antispam_modes=["off", "observe", "on"],
            antispam_boot_mode="observe",
            antispam_quarantine_seconds=600,
            antispam_persistent_settings=False,
            antispam_hardware_tested=True,
            daily_status_antispam=True,
            scramble=False,
        )
        self.manifest["control_commands"] += ["guard", "spamlist"]

    def test_v065_requires_approved_base_antispam_daily_and_hardware_validation(self):
        self.traffic_manifest()
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        self.assertEqual(result["tag"], "legion-v0.6.5-aaaaaaa")
        for term in ("/guard", "/spamlist", "S2", "0.7.0", "d5f1619"):
            self.assertIn(term, result["notes"])
        for field, value in (
            ("commit", "4c89b69" + "0" * 33),
            ("apc_adaptive_rf_power", False),
            ("apc_candidate_stage", "S1"),
            ("apc_rf_minimum_dbm", 18),
            ("antispam", False),
            ("antispam_boot_mode", "on"),
            ("antispam_persistent_settings", True),
            ("daily_status_antispam", False),
            ("scramble", True),
            ("ota_hardware_tested", False),
            ("antispam_hardware_tested", False),
            ("hardware_tested", False),
            ("apc_hardware_tested", False),
        ):
            with self.subTest(field=field):
                self.traffic_manifest()
                self.manifest[field] = value
                self.write_manifest()
                with self.assertRaises(ValueError):
                    release.prepare_release(self.directory, self.commit)

    def test_v066_requires_name_ignores_and_one_hour_scramble(self):
        self.traffic_manifest()
        self.manifest.update(
            legion_version="0.6.6",
            advertised_firmware_version="2.8.2.Legion0.6.6",
            hardware_tested=False,
            ota_hardware_tested=False,
            apc_hardware_tested=False,
            antispam_hardware_tested=False,
            name_ignore=True,
            scramble=True,
            scramble_duration_seconds=3600,
        )
        self.manifest["control_commands"] += ["unignorename", "scramble"]
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        self.assertEqual(result["tag"], "legion-v0.6.6-aaaaaaa")
        self.assertFalse(result["prerelease"])
        for term in (
            "/ignore name",
            "/unignorename",
            "/scramble",
            "60 minutes",
            "English manual",
        ):
            self.assertIn(term, result["notes"])
        for field, value in (
            ("name_ignore", False),
            ("scramble", False),
            ("scramble_duration_seconds", 60),
        ):
            with self.subTest(field=field):
                original = self.manifest[field]
                self.manifest[field] = value
                self.write_manifest()
                with self.assertRaises(ValueError):
                    release.prepare_release(self.directory, self.commit)
                self.manifest[field] = original

    def test_v070_quality_of_life_release_checks_daily_features_and_commands(self):
        self.traffic_manifest()
        self.manifest.update(
            legion_version="0.7.0",
            advertised_firmware_version="2.8.2.Legion0.7.0",
            hardware_tested=False,
            ota_hardware_tested=False,
            apc_hardware_tested=False,
            antispam_hardware_tested=False,
            name_ignore=True,
            scramble=True,
            scramble_duration_seconds=3600,
            daily_battery_balance=True,
            daily_mesh_health=True,
            cpu_thermal_hibernation=True,
            hibernation_notices=True,
        )
        self.manifest["control_commands"] += [
            "unignorename",
            "scramble",
            "arm",
            "disarm",
        ]
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        self.assertEqual(result["tag"], "legion-v0.7.0-aaaaaaa")
        self.assertFalse(result["prerelease"])
        for term in (
            "MeshHealth",
            "/arm",
            "/disarm",
            "pending hardware testing",
            "English manual",
        ):
            self.assertIn(term, result["notes"])
        for field in (
            "daily_battery_balance",
            "daily_mesh_health",
            "cpu_thermal_hibernation",
            "hibernation_notices",
        ):
            with self.subTest(field=field):
                self.manifest[field] = False
                self.write_manifest()
                with self.assertRaises(ValueError):
                    release.prepare_release(self.directory, self.commit)
                self.manifest[field] = True
        self.manifest["control_commands"].remove("disarm")
        self.write_manifest()
        with self.assertRaises(ValueError):
            release.prepare_release(self.directory, self.commit)

    def v071_manifest(self):
        self.traffic_manifest()
        self.manifest.update(
            legion_version="0.7.1",
            meshtastic_version="2.8.3",
            advertised_firmware_version="2.8.3.Legion0.7.1",
            commit="a8f6f580476f0884965bc24fc94e6c0f24867dcb",
            name_ignore=True,
            scramble=True,
            scramble_duration_seconds=3600,
            daily_battery_balance=True,
            daily_mesh_health=True,
            cpu_thermal_hibernation=True,
            hibernation_notices=True,
            daily_unique_estimates=True,
            flash_failed_save_cleanup=True,
            fixed_position_notice=True,
            fixed_position_notice_first_seconds=300,
            fixed_position_notice_repeat_seconds=43200,
        )
        self.manifest["control_commands"] += [
            "unignorename",
            "scramble",
            "arm",
            "disarm",
        ]

    def test_v071_requires_pinned_base_and_the_planned_features(self):
        self.v071_manifest()
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        self.assertEqual(result["tag"], "legion-v0.7.1-aaaaaaa")
        self.assertFalse(result["prerelease"])
        for term in ("Bugfixes: daily report", "a8f6f58", "5 minutes", "12 hours"):
            self.assertIn(term, result["notes"])
        for field, invalid in (
            ("commit", "d5f16191ca28b01b5024f590f04a67f25d66f1b1"),
            ("daily_unique_estimates", False),
            ("flash_failed_save_cleanup", False),
            ("fixed_position_notice", False),
            ("fixed_position_notice_first_seconds", 0),
            ("fixed_position_notice_repeat_seconds", 60),
        ):
            original = self.manifest[field]
            self.manifest[field] = invalid
            self.write_manifest()
            with self.subTest(field=field), self.assertRaises(ValueError):
                release.prepare_release(self.directory, self.commit)
            self.manifest[field] = original

    def v072_manifest(self):
        self.v071_manifest()
        self.manifest.update(
            legion_version="0.7.2",
            advertised_firmware_version="2.8.3.Legion0.7.2",
            commit="d0f4096788545fb3c5e22d2a7e52ac6c268caac1",
            apc_boot_mode="saved-arm-or-off",
            antispam_boot_mode="saved-arm-or-observe",
            apc_persistent_settings=True,
            antispam_persistent_settings=True,
            short_name_selectors=True,
            daily_query=True,
            position_query=True,
            channel_list_query=True,
            persistent_arm=True,
            persistence_report=True,
            drakarys=True,
            hardware_tested=False,
            new_features_hardware_tested=False,
        )
        self.manifest["control_commands"] += [
            "daily",
            "position",
            "listchannels",
            "dracarys",
        ]

    def test_v072_requires_new_base_commands_and_saved_arm_contract(self):
        self.v072_manifest()
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        self.assertEqual(result["tag"], "legion-v0.7.2-aaaaaaa")
        self.assertFalse(result["prerelease"])
        for term in (
            "d0f4096",
            "/arm permanent",
            "/listchannels",
            "/daily",
            "HW status",
        ):
            self.assertIn(term, result["notes"])
        for field, invalid in (
            ("commit", "a8f6f580476f0884965bc24fc94e6c0f24867dcb"),
            ("short_name_selectors", False),
            ("daily_query", False),
            ("position_query", False),
            ("channel_list_query", False),
            ("persistent_arm", False),
            ("persistence_report", False),
            ("drakarys", False),
            ("apc_boot_mode", "off"),
            ("antispam_boot_mode", "observe"),
            ("apc_persistent_settings", False),
            ("antispam_persistent_settings", False),
            ("control_commands", self.manifest["control_commands"][:-1]),
        ):
            original = self.manifest[field]
            self.manifest[field] = invalid
            self.write_manifest()
            with self.subTest(field=field), self.assertRaises(ValueError):
                release.prepare_release(self.directory, self.commit)
            self.manifest[field] = original

    def v073_manifest(self):
        self.v072_manifest()
        self.manifest.update(
            legion_version="0.7.3",
            advertised_firmware_version="2.8.3.Legion0.7.3",
            commit="65961e2cd524f1746e855357c1991a9d3f639892",
            cxx_standard=20,
            zerohop_recency=True,
            rf_hopstats=True,
            rf_relays=True,
            rf_counters_saturating=True,
            rf_receive_scope="physical-lora-frames-home-profile",
            rf_relay_identity="last-relay-byte",
            watch=True,
            watch_capacity=4,
            watch_report_pages=4,
            watch_persistent=False,
            system_diagnostics=True,
            sys_flash_writes=False,
            cc310_warm_session_ms=100,
            cc310_warm_session_serialized=True,
            api_reader_byte_budget=1024,
            api_reader_time_budget_ms=5,
            api_reader_frame_budget=1,
            developer_profiling=False,
            debug_logging=False,
        )
        self.manifest["control_commands"] += ["hopstats", "relays", "watch", "sys"]

    def test_v074_keeps_v073_features_and_rejects_other_bases(self):
        self.v073_manifest()
        self.manifest.update(
            legion_version="0.7.4",
            meshtastic_version="2.8.4",
            advertised_firmware_version="2.8.4.Legion0.7.4",
            upstream_release="v2.8.4.518d1da Alpha",
            commit="518d1da5acdee1ac7d61f186f7c8f7dc87c5210a",
        )
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        self.assertEqual(result["tag"], "legion-v0.7.4-aaaaaaa")
        self.assertFalse(result["prerelease"])
        self.assertIn("2.8.4.Legion0.7.4", result["notes"])
        self.assertNotIn("# Legion 0.7.3", result["notes"])
        for field, invalid in (
            ("commit", "65961e2cd524f1746e855357c1991a9d3f639892"),
            ("upstream_release", "v2.8.4.24904d0 Alpha"),
            ("persistent_arm", False),
            ("watch", False),
        ):
            original = self.manifest[field]
            self.manifest[field] = invalid
            self.write_manifest()
            with self.subTest(field=field), self.assertRaises(ValueError):
                release.prepare_release(self.directory, self.commit)
            self.manifest[field] = original

    def test_v073_requires_observation_scope_and_safe_production_settings(self):
        self.v073_manifest()
        self.write_manifest()
        result = release.prepare_release(self.directory, self.commit)
        self.assertEqual(result["tag"], "legion-v0.7.3-aaaaaaa")
        for term in ("65961e2", "/watch", "/sys", "/hopstats", "/relays", "HW status"):
            self.assertIn(term, result["notes"])
        for field, invalid in (
            ("commit", "d0f4096788545fb3c5e22d2a7e52ac6c268caac1"),
            ("watch_capacity", 8),
            ("watch_persistent", True),
            ("sys_flash_writes", True),
            ("rf_receive_scope", "decoded-only"),
            ("rf_relay_identity", "full-nodeid"),
            ("api_reader_frame_budget", 0),
            ("debug_logging", True),
            ("developer_profiling", True),
            ("control_commands", self.manifest["control_commands"][:-1]),
        ):
            original = self.manifest[field]
            self.manifest[field] = invalid
            self.write_manifest()
            with self.subTest(field=field), self.assertRaises(ValueError):
                release.prepare_release(self.directory, self.commit)
            self.manifest[field] = original

    def test_v042_notes_record_verified_commands_and_pending_automatic_restore(self):
        self.v041_manifest()
        self.manifest.update(
            legion_version="0.4.2", advertised_firmware_version="2.8.2.Legion0.4.2"
        )
        self.manifest["ble_dfu_validation"][
            "write_authorization_contract_checked"
        ] = True
        self.write_manifest()
        notes = release.prepare_release(self.directory, self.commit)["notes"]
        self.assertIn(
            "status, replacement and deletion—are verified on hardware", notes
        )
        self.assertIn("Automatic emergency restoration from a saved backup", notes)
        self.assertIn("remain pending hardware verification", notes)
        for term in ("dfu", "ota", "bootloader", "owner reports", "0.5.0"):
            self.assertNotIn(term, notes.lower())


if __name__ == "__main__":
    unittest.main()
