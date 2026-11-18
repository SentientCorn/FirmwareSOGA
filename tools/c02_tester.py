#!/usr/bin/env python3
"""
CLI Runner Pengujian Paket C02 (Logika Otomatis, Manual, dan Dwell) — TOMI / SOGA Farm
Mendukung injeksi sensor simulasi ke NodeControl tanpa mengubah firmware produksi:
  1. USB Serial ke NodeControl_ESP32 (--serial COMx)
  2. MQTT Broker (--mqtt <host> [--mqtt-user ... --mqtt-pass ...])
  3. Mode Simulasi Offline (--simulate)

Menyimpan bukti mentah:
  - C02_<tanggal>_config-aktif.json
  - C02_<tanggal>_timeline.csv     (untuk plot GAMBAR C02-1)
  - C02_<tanggal>_tabel-skenario.csv (untuk tabel skenario C02-01..C02-08)
  - C02_<tanggal>_raw-log.jsonl
"""

from __future__ import annotations

import argparse
import csv
import datetime as dt
import json
import queue
import sys
import threading
import time
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from c03_tester import (  # noqa: E402
    BaseTransport,
    MqttTransport,
    SerialTransport,
    list_serial_ports,
    now_iso,
    prompt_float,
    prompt_int,
    prompt_str,
    today_str,
)


SCENARIO_ORDER = [
    "C02-01",
    "C02-02",
    "C02-03",
    "C02-04",
    "C02-05",
    "C02-06",
    "C02-07",
    "C02-08",
]

AUTO_SEQUENCE = [
    "C02-08",
    "C02-03",
    "C02-02",
    "C02-04",
    "C02-01",
    "C02-05",
    "C02-06",
    "C02-07",
]

SCENARIO_DESC = {
    "C02-01": "PV di bawah ambang aktif (auto ON -> memicu siram & masuk dwell)",
    "C02-02": "PV tepat pada ambang (operator '<' -> tidak menyiram)",
    "C02-03": "PV di atas ambang (within_deadband -> tidak menyiram)",
    "C02-04": "PV rendah, otomatis dinonaktifkan (ready_to_water, STANDBY)",
    "C02-05": "Dwell masih aktif (WAIT_ABSORPTION -> menahan siram meski PV rendah)",
    "C02-06": "Dwell berakhir (keluar WAIT_ABSORPTION -> evaluasi pemicu berikutnya)",
    "C02-07": "Perintah manual pada mode diizinkan (auto OFF + siram=1 -> ACK DONE)",
    "C02-08": "Input kelembapan tidak valid/kosong (vmc_online=0, failsafe menahan)",
}


def clamp(val: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, val))


class C02SerialTransport(SerialTransport):
    def send_sensor_json(self, payload: Dict[str, Any]) -> None:
        self.send_json(payload)


class C02MqttTransport(MqttTransport):
    def __init__(self, *args: Any, **kwargs: Any) -> None:
        super().__init__(*args, **kwargs)
        self.topic_sim_sensor = f"gh/{self.gh_id}/node/99/telemetry"

    def send_sensor_json(self, payload: Dict[str, Any]) -> None:
        pkt = dict(payload)
        pkt.setdefault("target_ctrl", "*")
        pkt.setdefault("num", 99)
        raw = json.dumps(pkt, separators=(",", ":")).encode("utf-8")
        if self._use_paho:
            info = self._client.publish(self.topic_sim_sensor, raw)
            info.wait_for_publish(timeout=3.0)
        else:
            self._client.publish(self.topic_sim_sensor, raw)


class C02SimulateTransport(BaseTransport):
    """Simulator mesin status NodeControl_STM32 (app_rtos.c + ctrl_fertigation.c) untuk tes skrip."""

    def __init__(self) -> None:
        super().__init__()
        self._lock = threading.Lock()
        self._stop_evt = threading.Event()
        self._tick_thread: Optional[threading.Thread] = None

        self.calib: Dict[str, float] = {
            "rate_air": 0.050,
            "rate_a": 0.015,
            "rate_b": 0.015,
            "rate_out": 0.080,
            "tank_h": 30.0,
            "tank_empty": 27.0,
            "tank_area": 706.86,
            "us_offset": 0.0,
            "us_scale": 1.0,
            "kalman_q": 0.005,
            "kalman_r": 0.250,
        }
        self.ctrl: Dict[str, Any] = {
            "deadband": 5.0,
            "sp_base": 70.0,
            "sp_gain": 5.0,
            "sp_min": 70.0,
            "sp_max": 80.0,
            "dwell_s": 900,
            "mix_s": 10,
            "valve_ms": 250,
            "timeout_s": 180,
            "nut_int_min": 30,
            "fault_retry_s": 60,
            "vmc_mode": 0,
            "vmc_failsafe": 1,
            "auto_boot": 0,
        }
        self.recipe: Dict[str, float] = {
            "vol_air": 4.0,
            "vol_a": 0.10,
            "vol_b": 0.10,
            "vol_out": 1.5,
            "l_per_pct": 0.50,
        }

        self.current_vpd = 1.0
        self.current_moisture = 100.0
        self.min_moisture = 100.0
        self.vpd_online = 0
        self.vmc_online = 0
        self.is_auto_mode = 0
        self.status_mesin = "STANDBY"
        self.dwell_until = 0.0
        self.dosing_until = 0.0
        self.latch_dosing_event = False
        self._last_hb = 0.0

    def connect(self) -> None:
        self._stop_evt.clear()
        self._tick_thread = threading.Thread(target=self._loop, daemon=True)
        self._tick_thread.start()

    def close(self) -> None:
        super().close()
        self._stop_evt.set()
        if self._tick_thread is not None:
            self._tick_thread.join(timeout=1.0)

    def reset_vmc_cache(self) -> None:
        with self._lock:
            self.vmc_online = 0
            self.current_moisture = 100.0
            self.min_moisture = 100.0
            self.status_mesin = "STANDBY"
            self.dwell_until = 0.0
            self.dosing_until = 0.0
            self.latch_dosing_event = False

    def _compute_sp(self) -> float:
        sp = float(self.ctrl["sp_base"]) + float(self.ctrl["sp_gain"]) * self.current_vpd
        return clamp(sp, float(self.ctrl["sp_min"]), float(self.ctrl["sp_max"]))

    def _get_pv(self) -> float:
        if self.vmc_online == 0:
            return 100.0
        return self.min_moisture if int(self.ctrl["vmc_mode"]) == 1 else self.current_moisture

    def _emit_heartbeat(self) -> None:
        sp = self._compute_sp()
        self.push_rx(
            {
                "type": "heartbeat",
                "node": "SOGA-CTRL-01",
                "status": self.status_mesin,
                "tank_vol_L": 10.0,
                "tank_dist_cm": 15.8,
                "is_tank_empty": 0,
                "vpd": round(self.current_vpd, 2),
                "vpd_online": self.vpd_online,
                "sp": round(sp, 1),
                "vmc": round(self.current_moisture, 1),
                "vmc_min": round(self.min_moisture, 1),
                "vmc_online": self.vmc_online,
                "is_auto_mode": self.is_auto_mode,
                "uptime": int(time.monotonic()),
            }
        )

    def _loop(self) -> None:
        while not self._stop_evt.wait(timeout=0.15):
            now = time.monotonic()
            with self._lock:
                if self.status_mesin == "DISTRIBUSI_LAHAN":
                    if now >= self.dosing_until:
                        self.status_mesin = "WAIT_ABSORPTION"
                        self.dwell_until = now + max(1.0, float(self.ctrl["dwell_s"]))
                        self._emit_heartbeat()
                        self._last_hb = now
                elif self.status_mesin == "WAIT_ABSORPTION":
                    if now >= self.dwell_until:
                        self.status_mesin = "STANDBY"
                        self._emit_heartbeat()
                        self._last_hb = now

                if self.status_mesin == "STANDBY":
                    sp = self._compute_sp()
                    pv = self._get_pv()
                    threshold = sp - float(self.ctrl["deadband"])
                    moist_valid = (int(self.ctrl["vmc_failsafe"]) == 0) or (self.vmc_online > 0)
                    if self.is_auto_mode == 1 and moist_valid and pv < threshold:
                        self.latch_dosing_event = True
                        self.status_mesin = "DISTRIBUSI_LAHAN"
                        self.dosing_until = now + 0.35
                        self._emit_heartbeat()
                        self._last_hb = now

                if (now - self._last_hb) >= 0.5:
                    self._emit_heartbeat()
                    self._last_hb = now

    def _emit_params(self) -> None:
        self.push_rx({"type": "params", "grp": "calib", **self.calib})
        self.push_rx({"type": "params", "grp": "ctrl", **self.ctrl})
        self.push_rx({"type": "params", "grp": "recipe", **self.recipe})

    def send_sensor_json(self, payload: Dict[str, Any]) -> None:
        with self._lock:
            got_vpd = False
            got_soil = False
            if "vpd" in payload:
                self.current_vpd = float(payload["vpd"])
                self.vpd_online = 1
                got_vpd = True

            if "soil_moisture" in payload:
                act_cnt = int(payload.get("active_cnt", 5))
                if act_cnt != 0:
                    vals = [float(x) for x in payload["soil_moisture"]]
                    avg = float(payload.get("vmc_avg", sum(vals) / max(1, len(vals))))
                    self.current_moisture = avg
                    self.min_moisture = avg
                    self.vmc_online = 1
                    got_soil = True

            if got_vpd or got_soil:
                sp = self._compute_sp()
                pv = self._get_pv()
                err = sp - pv
                if self.latch_dosing_event:
                    action = "watering"
                    self.latch_dosing_event = False
                elif self.status_mesin == "WAIT_ABSORPTION":
                    action = "within_deadband"
                elif err > float(self.ctrl["deadband"]):
                    action = "ready_to_water"
                else:
                    action = "within_deadband"

                self.push_rx(
                    {
                        "type": "control_state",
                        "vpd": round(self.current_vpd, 2),
                        "vpd_online": self.vpd_online,
                        "sp": round(sp, 1),
                        "pv": round(pv, 1),
                        "vmc_min": round(self.min_moisture, 1),
                        "vmc_online": self.vmc_online,
                        "error": round(err, 1),
                        "action": action,
                    }
                )

    def send_json(self, payload: Dict[str, Any]) -> None:
        cmd = payload.get("cmd")
        if cmd == "get_params":
            with self._lock:
                self._emit_params()
            return

        if cmd == "set_param":
            with self._lock:
                changed = False
                for k, v in payload.items():
                    if k in self.calib:
                        self.calib[k] = float(v)
                        changed = True
                    elif k in self.ctrl:
                        self.ctrl[k] = v
                        changed = True
                    elif k in self.recipe:
                        self.recipe[k] = float(v)
                        changed = True
                self.push_rx(
                    {
                        "type": "cal_result",
                        "cmd": "set_param",
                        "ok": 1 if changed else 0,
                        "saved": 1 if payload.get("save") else 0,
                        "note": "diterapkan" if changed else "tidak ada kunci valid",
                    }
                )
                if changed:
                    self._emit_params()
            return

        if "auto_mode" in payload:
            with self._lock:
                self.is_auto_mode = 1 if int(payload["auto_mode"]) != 0 else 0
                self._emit_heartbeat()
            return

        if payload.get("siram") == 1:
            def _manual_run() -> None:
                with self._lock:
                    self.status_mesin = "DISTRIBUSI_LAHAN"
                    self._emit_heartbeat()
                time.sleep(0.35)
                with self._lock:
                    self.status_mesin = "WAIT_ABSORPTION"
                    self.dwell_until = time.monotonic() + max(1.0, float(self.ctrl["dwell_s"]))
                    self.push_rx(
                        {
                            "type": "ack",
                            "node": "SOGA-CTRL-01",
                            "status": "DONE",
                            "keterangan": "Siram Air Sukses",
                        }
                    )
                    self._emit_heartbeat()

            threading.Thread(target=_manual_run, daemon=True).start()
            return

        if any(k in payload for k in ("vpd", "soil_moisture")):
            self.send_sensor_json(payload)


class C02Runner:
    def __init__(
        self,
        tr: BaseTransport,
        out_dir: Path,
        sumber_input: str = "simulasi_injeksi",
        is_sim: bool = False,
        dwell_override_s: int = 15,
        ram_override: bool = True,
    ) -> None:
        self.tr = tr
        self.out_dir = out_dir
        self.sumber_input = sumber_input
        self.is_sim = is_sim
        self.dwell_override_s = dwell_override_s
        self.ram_override = ram_override

        self.start_mono = time.monotonic()
        self.current_scenario = "INIT"
        self.active_ctrl: Dict[str, Any] = {
            "sp_base": 70.0,
            "sp_gain": 5.0,
            "sp_min": 70.0,
            "sp_max": 80.0,
            "deadband": 5.0,
            "dwell_s": 900,
            "vmc_mode": 0,
            "vmc_failsafe": 1,
        }
        self.active_recipe: Dict[str, Any] = {
            "vol_air": 4.0,
            "vol_a": 0.1,
            "vol_b": 0.1,
            "vol_out": 1.5,
            "l_per_pct": 0.5,
        }
        self._orig_ram_backup: Optional[Dict[str, Any]] = None
        self._ram_overridden = False

        self.last_heartbeat: Optional[Dict[str, Any]] = None
        self.last_ctrl_state: Optional[Dict[str, Any]] = None
        self.scenario_results: Dict[str, Dict[str, Any]] = {}

        self.out_dir.mkdir(parents=True, exist_ok=True)
        day = today_str()
        self.raw_log_path = self.out_dir / f"C02_{day}_raw-log.jsonl"
        self.timeline_path = self.out_dir / f"C02_{day}_timeline.csv"
        self.table_path = self.out_dir / f"C02_{day}_tabel-skenario.csv"
        self.cfg_path = self.out_dir / f"C02_{day}_config-aktif.json"
        self._init_timeline_csv()

    def _init_timeline_csv(self) -> None:
        if (not self.timeline_path.exists()) or self.timeline_path.stat().st_size == 0:
            with self.timeline_path.open("w", newline="", encoding="utf-8") as f:
                w = csv.writer(f)
                w.writerow(
                    [
                        "timestamp",
                        "elapsed_s",
                        "skenario",
                        "event_type",
                        "sumber_input",
                        "vpd_kpa",
                        "pv_vmc_pct",
                        "setpoint_pct",
                        "ambang_pct",
                        "mode_auto",
                        "status_mesin",
                        "action",
                        "detail",
                    ]
                )

    def _log_raw(self, direction: str, payload: Dict[str, Any]) -> None:
        rec = {
            "timestamp": now_iso(),
            "elapsed_s": round(time.monotonic() - self.start_mono, 3),
            "skenario": self.current_scenario,
            "dir": direction,
            "payload": payload,
        }
        with self.raw_log_path.open("a", encoding="utf-8") as f:
            f.write(json.dumps(rec, separators=(",", ":")) + "\n")

    def _log_timeline(
        self,
        event_type: str,
        vpd: Any = "",
        pv: Any = "",
        sp: Any = "",
        ambang: Any = "",
        mode_auto: Any = "",
        status_mesin: Any = "",
        action: Any = "",
        detail: str = "",
    ) -> None:
        with self.timeline_path.open("a", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(
                [
                    now_iso(),
                    f"{time.monotonic() - self.start_mono:.2f}",
                    self.current_scenario,
                    event_type,
                    self.sumber_input,
                    vpd,
                    pv,
                    sp,
                    ambang,
                    mode_auto,
                    status_mesin,
                    action,
                    detail,
                ]
            )

    def _consume_msg(self, msg: Dict[str, Any]) -> None:
        self._log_raw("RX", msg)
        mtype = msg.get("type")
        deadband = float(self.active_ctrl.get("deadband", 5.0))

        if mtype == "params":
            grp = msg.get("grp")
            vals = {k: v for k, v in msg.items() if k not in ("type", "grp")}
            if grp == "ctrl":
                self.active_ctrl.update(vals)
            elif grp == "recipe":
                self.active_recipe.update(vals)
        elif mtype == "heartbeat":
            self.last_heartbeat = msg
            sp = msg.get("sp", "")
            ambang = f"{float(sp) - deadband:.1f}" if isinstance(sp, (int, float)) else ""
            pv = msg.get("vmc_min") if int(self.active_ctrl.get("vmc_mode", 0)) == 1 else msg.get("vmc", "")
            self._log_timeline(
                "heartbeat",
                vpd=msg.get("vpd", ""),
                pv=pv,
                sp=sp,
                ambang=ambang,
                mode_auto=msg.get("is_auto_mode", ""),
                status_mesin=msg.get("status", ""),
                action="",
                detail=f"vmc_online={msg.get('vmc_online', '')}",
            )
        elif mtype == "control_state":
            self.last_ctrl_state = msg
            sp = msg.get("sp", "")
            ambang = f"{float(sp) - deadband:.1f}" if isinstance(sp, (int, float)) else ""
            self._log_timeline(
                "control_state",
                vpd=msg.get("vpd", ""),
                pv=msg.get("pv", ""),
                sp=sp,
                ambang=ambang,
                mode_auto=self.last_heartbeat.get("is_auto_mode", "") if self.last_heartbeat else "",
                status_mesin=self.last_heartbeat.get("status", "") if self.last_heartbeat else "",
                action=msg.get("action", ""),
                detail=f"err={msg.get('error', '')},vmc_online={msg.get('vmc_online', '')}",
            )
        elif mtype == "ack":
            self._log_timeline(
                "ack",
                status_mesin=self.last_heartbeat.get("status", "") if self.last_heartbeat else "",
                action=msg.get("status", ""),
                detail=str(msg.get("keterangan", "")),
            )

    def send_cmd(self, payload: Dict[str, Any], detail: str = "") -> None:
        self._log_raw("TX_CMD", payload)
        self._log_timeline("tx_cmd", detail=detail or json.dumps(payload, separators=(",", ":")))
        self.tr.send_json(payload)

    def send_sensor(self, payload: Dict[str, Any]) -> None:
        self._log_raw("TX_INJECT", payload)
        sp, ambang = self.compute_sp_threshold(float(payload["vpd"])) if "vpd" in payload else ("", "")
        self._log_timeline(
            "tx_inject",
            vpd=payload.get("vpd", ""),
            pv=payload.get("vmc_avg", ""),
            sp=f"{sp:.1f}" if isinstance(sp, float) else "",
            ambang=f"{ambang:.1f}" if isinstance(ambang, float) else "",
            detail=json.dumps(payload, separators=(",", ":")),
        )
        if hasattr(self.tr, "send_sensor_json"):
            self.tr.send_sensor_json(payload)  # type: ignore[attr-defined]
        else:
            self.tr.send_json(payload)

    def drain_and_wait(
        self,
        predicate: Optional[Callable[[Dict[str, Any]], bool]],
        timeout_s: float,
    ) -> Tuple[Optional[Dict[str, Any]], List[Dict[str, Any]]]:
        captured: List[Dict[str, Any]] = []
        matched: Optional[Dict[str, Any]] = None
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            rem = max(0.05, min(0.2, deadline - time.monotonic()))
            try:
                _, msg = self.tr._rx_queue.get(timeout=rem)  # type: ignore[attr-defined]
            except queue.Empty:
                if predicate is None:
                    continue
                continue
            self._consume_msg(msg)
            captured.append(msg)
            if predicate is not None and predicate(msg):
                matched = msg
                break
        return matched, captured

    def pump_events(self, duration_s: float) -> List[Dict[str, Any]]:
        _, captured = self.drain_and_wait(None, duration_s)
        return captured

    def compute_sp_threshold(self, vpd_kpa: float = 1.0) -> Tuple[float, float]:
        sp_base = float(self.active_ctrl.get("sp_base", 70.0))
        sp_gain = float(self.active_ctrl.get("sp_gain", 5.0))
        sp_min = float(self.active_ctrl.get("sp_min", 70.0))
        sp_max = float(self.active_ctrl.get("sp_max", 80.0))
        deadband = float(self.active_ctrl.get("deadband", 5.0))
        sp = clamp(sp_base + sp_gain * vpd_kpa, sp_min, sp_max)
        threshold = sp - deadband
        return sp, threshold

    def fetch_and_save_params(self) -> bool:
        self.current_scenario = "CONFIG"
        self.tr.clear_rx()
        self.send_cmd({"cmd": "get_params"}, "ambil konfigurasi awal")
        pkts: List[Dict[str, Any]] = []
        deadline = time.monotonic() + (2.0 if self.is_sim else 5.0)
        while len(pkts) < 3 and time.monotonic() < deadline:
            m, _ = self.drain_and_wait(lambda x: x.get("type") == "params", max(0.3, deadline - time.monotonic()))
            if m is not None:
                pkts.append(m)
        if not pkts:
            print("[!] Tidak ada balasan get_params dari STM32 (memakai fallback parameter default).")
            return False

        grouped: Dict[str, Any] = {}
        for p in pkts:
            grp = str(p.get("grp", "unknown"))
            grouped[grp] = {k: v for k, v in p.items() if k not in ("type", "grp")}

        doc = {"captured_at": now_iso(), "sumber_input": self.sumber_input, "groups": grouped}
        self.cfg_path.write_text(json.dumps(doc, indent=2), encoding="utf-8")
        sp, ambang = self.compute_sp_threshold(1.0)
        print(f"  Konfigurasi tersimpan -> {self.cfg_path}")
        print(f"  Saat VPD=1.00 kPa: SP={sp:.1f}%, Deadband={self.active_ctrl.get('deadband')}%, Ambang=< {ambang:.1f}%")
        return True

    def apply_ram_speedup(self) -> None:
        if not self.ram_override or self._ram_overridden:
            return
        self._orig_ram_backup = {
            "dwell_s": int(round(float(self.active_ctrl.get("dwell_s", 900)))),
            "mix_s": int(round(float(self.active_ctrl.get("mix_s", 10)))),
            "vol_out": float(self.active_recipe.get("vol_out", 1.5)),
            "vol_air": float(self.active_recipe.get("vol_air", 4.0)),
            "l_per_pct": float(self.active_recipe.get("l_per_pct", 0.5)),
        }
        cmd = {
            "cmd": "set_param",
            "dwell_s": self.dwell_override_s,
            "vol_out": 0.2,
            "vol_air": 0.2,
            "mix_s": 2,
            "l_per_pct": 0.0,
            "save": 0,
        }
        self.current_scenario = "SETUP_RAM"
        self.send_cmd(cmd, "override timer sementara RAM (save=0)")
        self.drain_and_wait(lambda m: m.get("type") == "cal_result", 1.5 if self.is_sim else 4.0)
        self.pump_events(0.3 if self.is_sim else 0.8)
        self._ram_overridden = True
        print(f"  Override RAM sementara aktif (save=0): dwell_s={self.dwell_override_s}s, vol_out=0.2L, l_per_pct=0")

    def restore_ram_params(self) -> None:
        if not self._ram_overridden or not self._orig_ram_backup:
            return
        self.current_scenario = "RESTORE_RAM"
        cmd = {"cmd": "set_param", **self._orig_ram_backup, "save": 0}
        self.send_cmd(cmd, "pulihkan parameter RAM semula")
        self.drain_and_wait(lambda m: m.get("type") == "cal_result", 1.5 if self.is_sim else 3.0)
        self._ram_overridden = False
        print("  Parameter RAM dikembalikan ke nilai semula.")

    def _inject_vpd_and_vmc(self, vpd: float, vmc_avg: Optional[float], active_cnt: int = 5) -> Tuple[Optional[Dict[str, Any]], Optional[Dict[str, Any]]]:
        vpd_pkt = {"type": "telemetry", "node": "Soga_VPD_1", "vpd": round(vpd, 2), "temp": 28.5, "humidity": 70.0}
        self.send_sensor(vpd_pkt)
        st_vpd, _ = self.drain_and_wait(lambda m: m.get("type") == "control_state", 1.5 if self.is_sim else 3.0)

        if vmc_avg is None:
            return st_vpd, None

        vmc_val = round(vmc_avg, 1)
        vmc_pkt = {
            "type": "telemetry",
            "node": "Soga_VMC_1",
            "vmc_slot": 1,
            "active_cnt": active_cnt,
            "soil_moisture": [vmc_val, vmc_val, vmc_val, vmc_val, vmc_val],
            "vmc_avg": vmc_val,
        }
        self.send_sensor(vmc_pkt)
        st_vmc, _ = self.drain_and_wait(lambda m: m.get("type") == "control_state", 1.5 if self.is_sim else 4.0)
        return st_vpd, st_vmc

    def _record_result(
        self,
        sc_id: str,
        pv_str: str,
        sp: float,
        ambang: float,
        mode_str: str,
        dwell_str: str,
        harapan: str,
        hasil_program: str,
        aksi_fisik: str,
        passed: Optional[bool],
    ) -> None:
        if passed is True:
            status_str = "LULUS"
        elif passed is False:
            status_str = "GAGAL"
        else:
            status_str = "TIDAK DIEVALUASI"

        self.scenario_results[sc_id] = {
            "skenario": sc_id,
            "sumber_input": self.sumber_input,
            "pv_pct": pv_str,
            "setpoint_pct": f"{sp:.1f}",
            "ambang_pct": f"{ambang:.1f}",
            "mode": mode_str,
            "status_dwell": dwell_str,
            "harapan": harapan,
            "hasil_program": hasil_program,
            "aksi_fisik": aksi_fisik,
            "status": status_str,
            "waktu_uji": now_iso(),
        }
        print(f"  [{sc_id}] {status_str} | {hasil_program} | Aksi: {aksi_fisik}")
        self.save_scenario_table()

    def save_scenario_table(self) -> None:
        fields = [
            "skenario",
            "sumber_input",
            "pv_pct",
            "setpoint_pct",
            "ambang_pct",
            "mode",
            "status_dwell",
            "harapan",
            "hasil_program",
            "aksi_fisik",
            "status",
            "waktu_uji",
        ]
        with self.table_path.open("w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=fields)
            w.writeheader()
            for sc_id in SCENARIO_ORDER:
                if sc_id in self.scenario_results:
                    w.writerow(self.scenario_results[sc_id])

    def _get_dwell_remaining(self) -> int:
        # Pastikan tidak sedang dalam WAIT_ABSORPTION sebelum tes non-dwell
        hb = self.last_heartbeat
        if hb and hb.get("status") == "WAIT_ABSORPTION":
            wait_s = int(self.active_ctrl.get("dwell_s", 15)) + 6
            print(f"  Menunggu WAIT_ABSORPTION berakhir (~{wait_s}s max)...")
            self.drain_and_wait(
                lambda m: m.get("type") == "heartbeat" and m.get("status") == "STANDBY",
                wait_s,
            )
        return 0

    def run_scenario(self, sc_id: str, interactive: bool = True) -> None:
        self.current_scenario = sc_id
        print(f"\n>>> Menjalankan {sc_id}: {SCENARIO_DESC[sc_id]}")
        sp, threshold = self.compute_sp_threshold(1.0)
        pv_below = round(threshold - 5.0, 1)
        pv_equal = round(threshold, 1)
        pv_above = round(threshold + 5.0, 1)
        pv_low = round(max(10.0, threshold - 15.0), 1)
        obs_no_trigger_s = 1.2 if self.is_sim else 6.5

        if sc_id == "C02-08":
            if self.is_sim and hasattr(self.tr, "reset_vmc_cache"):
                self.tr.reset_vmc_cache()  # type: ignore[attr-defined]
            self.pump_events(0.8 if self.is_sim else 6.0)
            hb = self.last_heartbeat
            if hb and int(hb.get("vmc_online", 0)) > 0:
                if interactive:
                    ans = prompt_str(
                        "vmc_online > 0 (cache VMC masih terisi). Reset STM32 sekarang lalu tekan Enter (atau ketik 'skip')",
                        "",
                    )
                    if ans.lower() == "skip":
                        self._record_result(
                            sc_id,
                            "N/A",
                            sp,
                            threshold,
                            "AUTO",
                            "NONAKTIF",
                            "Tertahan saat vmc_online=0 (vmc_failsafe=1)",
                            "Dilewati: cache VMC sudah terisi sebelum tes",
                            "-",
                            None,
                        )
                        return
                    self.pump_events(6.0)
                    hb = self.last_heartbeat
                if hb and int(hb.get("vmc_online", 0)) > 0:
                    self._record_result(
                        sc_id,
                        f"{hb.get('vmc', '?')} (online={hb.get('vmc_online')})",
                        sp,
                        threshold,
                        "AUTO",
                        "NONAKTIF",
                        "Tertahan saat vmc_online=0",
                        "Prasyarat tidak terpenuhi: vmc_online masih > 0 (butuh reset/timeout 7 menit)",
                        "-",
                        None,
                    )
                    return

            self.send_cmd({"auto_mode": 1}, "C02-08 auto ON saat VMC invalid/kosong")
            self.pump_events(0.3 if self.is_sim else 1.5)
            _, st_vmc = self._inject_vpd_and_vmc(1.0, 0.0, active_cnt=0)
            evs = self.pump_events(obs_no_trigger_s)
            hbs = [e for e in evs if e.get("type") == "heartbeat"]
            last_hb = hbs[-1] if hbs else self.last_heartbeat
            statuses = [str(e.get("status", "")) for e in hbs]
            triggered = any(s.startswith("DOSING_") or s in ("MIXING_CIRCULATION", "DISTRIBUSI_LAHAN", "WAIT_ABSORPTION") for s in statuses)
            vmc_on = int(last_hb.get("vmc_online", -1)) if last_hb else -1
            act = st_vmc.get("action", "") if st_vmc else ""
            ok = (not triggered) and (vmc_on == 0)
            self._record_result(
                sc_id,
                f"invalid(active_cnt=0),vmc_online={vmc_on}",
                sp,
                threshold,
                "AUTO",
                "NONAKTIF",
                "Menahan otomatis jika vmc_failsafe=1 & vmc_online=0",
                f"action={act}, statuses={statuses}",
                "Pompa & katup tetap OFF (tertahan failsafe)" if not triggered else "Pompa sempat ON",
                ok,
            )
            return

        if sc_id in ("C02-01", "C02-02", "C02-03", "C02-04"):
            self._get_dwell_remaining()

        if sc_id == "C02-03":
            self.send_cmd({"auto_mode": 1})
            self.pump_events(0.3 if self.is_sim else 1.2)
            _, st = self._inject_vpd_and_vmc(1.0, pv_above)
            evs = self.pump_events(obs_no_trigger_s)
            hbs = [e for e in evs if e.get("type") == "heartbeat"]
            statuses = [str(e.get("status", "")) for e in hbs]
            act = st.get("action", "") if st else ""
            triggered = any(s.startswith("DOSING_") or s in ("DISTRIBUSI_LAHAN", "WAIT_ABSORPTION") for s in statuses)
            ok = (act == "within_deadband") and (not triggered)
            self._record_result(
                sc_id,
                f"{pv_above:.1f}",
                sp,
                threshold,
                "AUTO",
                "NONAKTIF",
                "Tidak menyiram (within_deadband)",
                f"action={act}, statuses={statuses}",
                "Pompa/katup tidak aktif (STANDBY)" if not triggered else "Aktuator sempat aktif",
                ok,
            )
            return

        if sc_id == "C02-02":
            self.send_cmd({"auto_mode": 1})
            self.pump_events(0.3 if self.is_sim else 1.2)
            _, st = self._inject_vpd_and_vmc(1.0, pv_equal)
            evs = self.pump_events(obs_no_trigger_s)
            hbs = [e for e in evs if e.get("type") == "heartbeat"]
            statuses = [str(e.get("status", "")) for e in hbs]
            act = st.get("action", "") if st else ""
            triggered = any(s.startswith("DOSING_") or s in ("DISTRIBUSI_LAHAN", "WAIT_ABSORPTION") for s in statuses)
            ok = (act == "within_deadband") and (not triggered)
            self._record_result(
                sc_id,
                f"{pv_equal:.1f}",
                sp,
                threshold,
                "AUTO",
                "NONAKTIF",
                "Operator '<' (pv_now < threshold): tepat ambang tidak menyiram",
                f"action={act}, statuses={statuses}",
                "Pompa/katup tetap OFF (STANDBY)" if not triggered else "Aktuator sempat aktif",
                ok,
            )
            return

        if sc_id == "C02-04":
            self.send_cmd({"auto_mode": 0})
            self.pump_events(0.3 if self.is_sim else 1.2)
            _, st = self._inject_vpd_and_vmc(1.0, pv_low)
            evs = self.pump_events(obs_no_trigger_s)
            hbs = [e for e in evs if e.get("type") == "heartbeat"]
            statuses = [str(e.get("status", "")) for e in hbs]
            act = st.get("action", "") if st else ""
            last_auto = int(hbs[-1].get("is_auto_mode", -1)) if hbs else -1
            triggered = any(s.startswith("DOSING_") or s in ("DISTRIBUSI_LAHAN", "WAIT_ABSORPTION") for s in statuses)
            ok = (act == "ready_to_water") and (last_auto == 0) and (not triggered)
            self._record_result(
                sc_id,
                f"{pv_low:.1f}",
                sp,
                threshold,
                "MANUAL (auto=0)",
                "NONAKTIF",
                "Tidak memicu otomatis; status tetap STANDBY",
                f"action={act}, auto={last_auto}, statuses={statuses}",
                "Tidak ada aktuasi otomatis" if not triggered else "Aktuator sempat aktif",
                ok,
            )
            return

        if sc_id == "C02-01":
            self.send_cmd({"auto_mode": 1})
            self.pump_events(0.3 if self.is_sim else 1.2)
            _, st = self._inject_vpd_and_vmc(1.0, pv_below)
            wait_trig_s = 3.0 if self.is_sim else 20.0
            trig_msg, _ = self.drain_and_wait(
                lambda m: (
                    (m.get("type") == "control_state" and m.get("action") in ("watering", "nutrient_dosing"))
                    or (
                        m.get("type") == "heartbeat"
                        and str(m.get("status", ""))
                        in ("DOSING_AIR_BAKU", "DOSING_NUTRISI_A", "DOSING_NUTRISI_B", "MIXING_CIRCULATION", "DISTRIBUSI_LAHAN", "WAIT_ABSORPTION", "FAULT_TANK_EMPTY")
                    )
                ),
                wait_trig_s,
            )
            # Jika masih di DOSING/DISTRIBUSI, tunggu masuk WAIT_ABSORPTION (atau FAULT_TANK_EMPTY)
            final_hb = trig_msg if (trig_msg and trig_msg.get("type") == "heartbeat") else None
            if trig_msg is None or (final_hb and str(final_hb.get("status")) not in ("WAIT_ABSORPTION", "FAULT_TANK_EMPTY")):
                hb2, _ = self.drain_and_wait(
                    lambda m: m.get("type") == "heartbeat" and m.get("status") in ("WAIT_ABSORPTION", "FAULT_TANK_EMPTY"),
                    3.0 if self.is_sim else 20.0,
                )
                if hb2:
                    final_hb = hb2

            st_final = str(final_hb.get("status", "")) if final_hb else ""
            act = st.get("action", "") if st else ""
            if st_final == "WAIT_ABSORPTION":
                ok = True
                aksi = "Siklus otomatis berjalan lalu masuk WAIT_ABSORPTION"
            elif st_final == "FAULT_TANK_EMPTY":
                ok = False
                aksi = "Terpicu namun abort FAULT_TANK_EMPTY (tandon kosong/ultrasonik < min_safe)"
            else:
                ok = trig_msg is not None
                aksi = f"status akhir={st_final or 'tidak teramati'}"
            self._record_result(
                sc_id,
                f"{pv_below:.1f}",
                sp,
                threshold,
                "AUTO",
                "NONAKTIF -> AKTIF",
                "Memicu siram otomatis lalu masuk WAIT_ABSORPTION",
                f"init_action={act}, status_akhir={st_final}",
                aksi,
                ok,
            )
            return

        if sc_id == "C02-05":
            # Pastikan sedang WAIT_ABSORPTION
            if not self.last_heartbeat or self.last_heartbeat.get("status") != "WAIT_ABSORPTION":
                self.drain_and_wait(
                    lambda m: m.get("type") == "heartbeat" and m.get("status") == "WAIT_ABSORPTION",
                    2.0 if self.is_sim else 8.0,
                )
            if not self.last_heartbeat or self.last_heartbeat.get("status") != "WAIT_ABSORPTION":
                self._record_result(
                    sc_id,
                    f"{pv_low:.1f}",
                    sp,
                    threshold,
                    "AUTO",
                    str(self.last_heartbeat.get("status", "BUKAN_DWELL")) if self.last_heartbeat else "TIDAK_DIKETAHUI",
                    "Menahan proses selama WAIT_ABSORPTION",
                    "Prasyarat tidak terpenuhi: mesin tidak sedang di WAIT_ABSORPTION (jalankan C02-01/C02-07 dulu)",
                    "-",
                    None,
                )
                return

            _, st = self._inject_vpd_and_vmc(1.0, pv_low)
            evs = self.pump_events(1.0 if self.is_sim else 6.0)
            hbs = [e for e in evs if e.get("type") == "heartbeat"]
            statuses = [str(e.get("status", "")) for e in hbs]
            act = st.get("action", "") if st else ""
            held = (act == "within_deadband") and all(s == "WAIT_ABSORPTION" for s in statuses if s)
            self._record_result(
                sc_id,
                f"{pv_low:.1f}",
                sp,
                threshold,
                "AUTO",
                "AKTIF (WAIT_ABSORPTION)",
                "Menahan irigasi baru selama dwell aktif",
                f"action={act}, statuses={statuses}",
                "Irigasi ditahan (status tetap WAIT_ABSORPTION)" if held else "Keluar/menyiram sebelum dwell habis",
                held,
            )
            return

        if sc_id == "C02-06":
            dwell_cfg = int(self.active_ctrl.get("dwell_s", self.dwell_override_s))
            wait_max = max(5.0, float(dwell_cfg) + 12.0)
            print(f"  Menunggu timer dwell (~{dwell_cfg}s) berakhir lalu memantau pemicu ulang...")
            self.send_cmd({"auto_mode": 1})
            _, st_pre = self._inject_vpd_and_vmc(1.0, pv_low)

            end_msg, _ = self.drain_and_wait(
                lambda m: m.get("type") == "heartbeat" and m.get("status") != "WAIT_ABSORPTION",
                wait_max,
            )
            retriggered = False
            saw_standby = end_msg is not None and end_msg.get("status") == "STANDBY"
            st_after = ""
            if end_msg is not None:
                st_end = str(end_msg.get("status", ""))
                if st_end.startswith("DOSING_") or st_end in ("MIXING_CIRCULATION", "DISTRIBUSI_LAHAN"):
                    retriggered = True
                    st_after = st_end
                else:
                    # Masih STANDBY pada tick heartbeat, beri waktu 1-2 tick / suntik ulang pv_low
                    self._inject_vpd_and_vmc(1.0, pv_low)
                    trig2, _ = self.drain_and_wait(
                        lambda m: (
                            (m.get("type") == "control_state" and m.get("action") in ("watering", "nutrient_dosing"))
                            or (
                                m.get("type") == "heartbeat"
                                and str(m.get("status", ""))
                                in ("DOSING_AIR_BAKU", "DISTRIBUSI_LAHAN", "WAIT_ABSORPTION", "FAULT_TANK_EMPTY")
                            )
                        ),
                        3.0 if self.is_sim else 15.0,
                    )
                    if trig2 is not None:
                        retriggered = True
                        st_after = str(trig2.get("status", trig2.get("action", "")))

            ok = (end_msg is not None) and retriggered and (st_after != "FAULT_TANK_EMPTY")
            self._record_result(
                sc_id,
                f"{pv_low:.1f}",
                sp,
                threshold,
                "AUTO",
                "AKTIF -> SELESAI",
                "Keluar WAIT_ABSORPTION lalu evaluasi & memicu kembali saat PV < ambang",
                f"transisi_stanby={saw_standby}, pasca_dwell={st_after or 'tidak memicu'}",
                "Dwell berakhir dan sistem menyiram ulang" if ok else f"Respon pasca dwell={st_after}",
                ok,
            )
            return

        if sc_id == "C02-07":
            self._get_dwell_remaining()
            self.send_cmd({"auto_mode": 0})
            self.pump_events(0.3 if self.is_sim else 1.5)
            self.send_cmd({"siram": 1}, "perintah manual saat auto_mode=0")
            ack_msg, _ = self.drain_and_wait(lambda m: m.get("type") == "ack", 4.0 if self.is_sim else 35.0)
            ok = ack_msg is not None and ack_msg.get("status") == "DONE"
            ket = ack_msg.get("keterangan", "") if ack_msg else "tidak ada ACK"
            st_ack = ack_msg.get("status", "TIMEOUT") if ack_msg else "TIMEOUT"
            self._record_result(
                sc_id,
                "-",
                sp,
                threshold,
                "MANUAL (auto=0)",
                "RESET OLEH MANUAL",
                "Perintah manual siram tetap dieksekusi dengan interlock valve->pump",
                f"ack_status={st_ack}, ket={ket}",
                "Relay valve buka lebih dulu sebelum pompa ON, selesai DONE" if ok else f"Gagal/timeout ({ket})",
                ok,
            )
            return

    def print_summary(self) -> None:
        print("\n================ RINGKASAN HASIL C02 ================")
        if not self.scenario_results:
            print("  Belum ada skenario yang dijalankan.")
            return
        for sc_id in SCENARIO_ORDER:
            r = self.scenario_results.get(sc_id)
            if r:
                print(f"  {sc_id} | {r['status']:<16s} | PV={r['pv_pct']:<8s} | {r['hasil_program']}")
        print("-----------------------------------------------------")
        print(f"  Tabel Skenario : {self.table_path}")
        print(f"  Timeline CSV   : {self.timeline_path}")
        print(f"  Raw Log JSONL  : {self.raw_log_path}")
        print(f"  Config Aktif   : {self.cfg_path}")


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="CLI Runner Pengujian C02 Logika Otomatis, Manual & Dwell SOGA Farm")
    grp = p.add_mutually_exclusive_group()
    grp.add_argument("--serial", help="Port USB Serial NodeControl_ESP32 (mis. COM5)")
    grp.add_argument("--mqtt", help="Host/IP broker MQTT (mis. 10.21.27.83)")
    grp.add_argument("--simulate", action="store_true", help="Mode simulasi offline tanpa hardware")
    grp.add_argument("--list-ports", action="store_true", help="Tampilkan daftar port serial lalu keluar")

    p.add_argument("--baud", type=int, default=115200, help="Baudrate serial (default: 115200)")
    p.add_argument("--port", type=int, default=1883, help="Port broker MQTT (default: 1883)")
    p.add_argument("--gh", default="GH-004", help="ID Greenhouse untuk topik MQTT (default: GH-004)")
    p.add_argument("--node-id", default="Soga_Tank_Node", help="Node ID NodeControl_ESP32 (default: Soga_Tank_Node)")
    p.add_argument("--node-num", type=int, default=2, help="Nomor node NodeControl (default: 2)")
    p.add_argument("--mqtt-user", default=None, help="Username broker MQTT (opsional)")
    p.add_argument("--mqtt-pass", default=None, help="Password broker MQTT (opsional)")
    p.add_argument("--out-dir", default="hasil_c02", help="Folder output CSV/JSON bukti (default: hasil_c02)")
    p.add_argument("--dwell-s", type=int, default=15, help="Dwell sementara RAM dalam detik saat tes (default: 15)")
    p.add_argument("--no-ram-override", action="store_true", help="Jangan ubah timer sementara di RAM (pakai konfigurasi asli)")
    p.add_argument("--auto-run", action="store_true", help="Langsung jalankan semua 8 skenario C02 tanpa menu interaktif")
    p.add_argument("--sumber-input", default="simulasi_injeksi", help="Label sumber input pada tabel (default: simulasi_injeksi)")
    p.add_argument("--verbose-rx", action="store_true", help="Tampilkan semua pesan mentah yang diterima")
    return p


def main(argv: Optional[List[str]] = None) -> int:
    args = build_arg_parser().parse_args(argv)

    if args.list_ports:
        list_serial_ports()
        return 0

    is_sim = False
    if args.serial:
        tr: BaseTransport = C02SerialTransport(args.serial, args.baud, verbose_rx=args.verbose_rx)
        conn_label = f"Serial {args.serial} ({args.baud} bps)"
    elif args.mqtt:
        tr = C02MqttTransport(
            host=args.mqtt,
            port=args.port,
            gh_id=args.gh,
            node_id=args.node_id,
            node_num=args.node_num,
            username=args.mqtt_user,
            password=args.mqtt_pass,
            verbose_rx=args.verbose_rx,
        )
        conn_label = f"MQTT {args.mqtt}:{args.port} (gh={args.gh}, node={args.node_id} #{args.node_num})"
    elif args.simulate:
        tr = C02SimulateTransport()
        conn_label = "SIMULASI OFFLINE"
        is_sim = True
    else:
        print("Pilih salah satu mode koneksi: --serial COMx | --mqtt HOST | --simulate | --list-ports")
        return 2

    out_dir = Path(args.out_dir)
    try:
        tr.connect()
    except Exception as exc:
        print(f"[!] Gagal konek ({conn_label}): {exc}")
        return 1

    print("============================================================")
    print(f" SOGA C02 Tester — {conn_label}")
    print(f" Output bukti  : {out_dir.resolve()}")
    print(" Catatan       : Gunakan sumber_input simulasi/injeksi di C501.")
    print("============================================================")

    runner = C02Runner(
        tr=tr,
        out_dir=out_dir,
        sumber_input=args.sumber_input,
        is_sim=is_sim,
        dwell_override_s=max(1, args.dwell_s),
        ram_override=(not args.no_ram_override),
    )

    try:
        runner.fetch_and_save_params()
        if not args.no_ram_override:
            runner.apply_ram_speedup()

        if args.auto_run:
            for sc_id in AUTO_SEQUENCE:
                runner.run_scenario(sc_id, interactive=False)
            runner.print_summary()
            return 0

        while True:
            print(
                "\nMenu Utama C02:\n"
                "  1. Jalankan SEMUA 8 skenario otomatis (C02-08 -> ... -> C02-07)\n"
                "  2. Jalankan 1 skenario tertentu (C02-01 .. C02-08)\n"
                "  3. Injeksi manual VPD/VMC + rekam log\n"
                "  4. Ambil & simpan konfigurasi aktif (get_params)\n"
                "  5. Tampilkan ringkasan tabel hasil C02\n"
                "  0. Keluar (simpan & pulihkan RAM)"
            )
            choice = prompt_str("Pilih menu", "0")
            if choice == "1":
                for sc_id in AUTO_SEQUENCE:
                    runner.run_scenario(sc_id, interactive=True)
                runner.print_summary()
            elif choice == "2":
                for idx, sc_id in enumerate(SCENARIO_ORDER, start=1):
                    print(f"  {idx}. {sc_id} - {SCENARIO_DESC[sc_id]}")
                sel = prompt_int("Pilih nomor skenario (1..8)", 1, min_val=1)
                if 1 <= sel <= len(SCENARIO_ORDER):
                    runner.run_scenario(SCENARIO_ORDER[sel - 1], interactive=True)
                else:
                    print("[!] Nomor skenario tidak valid.")
            elif choice == "3":
                vpd = prompt_float("Injeksi VPD (kPa)", 1.0, min_val=0.0)
                vmc = prompt_float("Injeksi VMC (%) (atau <0 untuk skip VMC)", 65.0)
                runner.current_scenario = "MANUAL_INJECT"
                _, st = runner._inject_vpd_and_vmc(vpd, vmc if vmc >= 0 else None)
                print(f"  Balasan control_state: {st}")
                evs = runner.pump_events(1.0 if is_sim else 5.5)
                hbs = [e for e in evs if e.get("type") == "heartbeat"]
                if hbs:
                    print(f"  Heartbeat terbaru: status={hbs[-1].get('status')} auto={hbs[-1].get('is_auto_mode')}")
            elif choice == "4":
                runner.fetch_and_save_params()
            elif choice == "5":
                runner.print_summary()
            elif choice == "0" or choice == "":
                break
            else:
                print("[!] Pilihan tidak dikenal.")
    finally:
        runner.restore_ram_params()
        tr.close()

    return 0


if __name__ == "__main__":
    sys.exit(main())
