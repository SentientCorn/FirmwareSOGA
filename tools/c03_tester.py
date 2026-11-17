#!/usr/bin/env python3
"""
CLI Pengujian Paket C03 (Penakaran & Distribusi Outlet) — TOMI / SOGA Farm
Mendukung komunikasi ke NodeControl via:
  1. USB Serial ke NodeControl_ESP32 (--serial COMx)
  2. MQTT Broker (--mqtt <host> [--mqtt-user ... --mqtt-pass ...])
  3. Mode Simulasi Offline (--simulate)

Menyimpan bukti mentah (.csv dan .json) sesuai checklist dokumen C501 (fix.md).
"""

from __future__ import annotations

import argparse
import csv
import datetime as dt
import json
import math
import queue
import socket
import struct
import sys
import threading
import time
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple


JALUR_CHOICES = ("air", "nut_a", "nut_b", "out")
JALUR_RATE_KEY = {
    "air": "rate_air",
    "nut_a": "rate_a",
    "nut_b": "rate_b",
    "out": "rate_out",
}
EDITABLE_CALIB_KEYS = [
    ("rate_air", "Laju alir Air Baku (L/s)", "rate_air"),
    ("rate_a", "Laju alir Nutrisi A (L/s)", "rate_a"),
    ("rate_b", "Laju alir Nutrisi B (L/s)", "rate_b"),
    ("rate_out", "Laju alir Pompa Irigasi (L/s)", "rate_out"),
    ("us_offset", "Offset Ultrasonik (cm)", "us_offset"),
    ("us_scale", "Skala Ultrasonik", "us_scale"),
    ("kalman_q", "Kalman Process Noise Q", "kalman_q"),
    ("kalman_r", "Kalman Measurement Noise R", "kalman_r"),
]


def extract_json_from_line(line: str) -> Optional[Dict[str, Any]]:
    start = line.find("{")
    end = line.rfind("}")
    if start < 0 or end <= start:
        return None
    snippet = line[start : end + 1]
    try:
        obj = json.loads(snippet)
        return obj if isinstance(obj, dict) else None
    except json.JSONDecodeError:
        return None


def now_iso() -> str:
    return dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S")


def today_str() -> str:
    return dt.datetime.now().strftime("%Y-%m-%d")


class BaseTransport:
    def __init__(self) -> None:
        self._rx_queue: "queue.Queue[Tuple[float, Dict[str, Any]]]" = queue.Queue()
        self._closed = False

    def connect(self) -> None:
        raise NotImplementedError

    def send_json(self, payload: Dict[str, Any]) -> None:
        raise NotImplementedError

    def close(self) -> None:
        self._closed = True

    def clear_rx(self) -> None:
        while not self._rx_queue.empty():
            try:
                self._rx_queue.get_nowait()
            except queue.Empty:
                break

    def push_rx(self, msg: Dict[str, Any]) -> None:
        self._rx_queue.put((time.monotonic(), msg))

    def wait_for(
        self,
        predicate: Callable[[Dict[str, Any]], bool],
        timeout_s: float = 10.0,
    ) -> Optional[Dict[str, Any]]:
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline and not self._closed:
            rem = max(0.05, min(0.25, deadline - time.monotonic()))
            try:
                _, msg = self._rx_queue.get(timeout=rem)
            except queue.Empty:
                continue
            if predicate(msg):
                return msg
        return None

    def collect_matching(
        self,
        predicate: Callable[[Dict[str, Any]], bool],
        max_items: int,
        timeout_s: float = 5.0,
    ) -> List[Dict[str, Any]]:
        results: List[Dict[str, Any]] = []
        deadline = time.monotonic() + timeout_s
        while len(results) < max_items and time.monotonic() < deadline and not self._closed:
            rem = max(0.05, min(0.25, deadline - time.monotonic()))
            try:
                _, msg = self._rx_queue.get(timeout=rem)
            except queue.Empty:
                continue
            if predicate(msg):
                results.append(msg)
        return results


class SerialTransport(BaseTransport):
    def __init__(self, port: str, baud: int = 115200, verbose_rx: bool = False) -> None:
        super().__init__()
        self.port = port
        self.baud = baud
        self.verbose_rx = verbose_rx
        self._ser: Any = None
        self._thread: Optional[threading.Thread] = None
        self._stop_evt = threading.Event()

    def connect(self) -> None:
        try:
            import serial  # type: ignore
        except ImportError as exc:
            raise RuntimeError("Modul 'pyserial' belum terpasang (pip install pyserial).") from exc

        self._ser = serial.Serial(self.port, self.baud, timeout=0.1)
        time.sleep(0.3)
        self._ser.reset_input_buffer()
        self._stop_evt.clear()
        self._thread = threading.Thread(target=self._reader_loop, daemon=True)
        self._thread.start()

    def _reader_loop(self) -> None:
        buf = bytearray()
        while not self._stop_evt.is_set() and self._ser is not None:
            try:
                data = self._ser.read(self._ser.in_waiting or 1)
            except Exception:
                break
            if not data:
                continue
            buf.extend(data)
            while b"\n" in buf:
                raw_line, _, rest = buf.partition(b"\n")
                buf = bytearray(rest)
                text = raw_line.decode("utf-8", errors="replace").strip()
                if not text:
                    continue
                if self.verbose_rx:
                    print(f"[RX RAW] {text}")
                obj = extract_json_from_line(text)
                if obj is not None:
                    self.push_rx(obj)

    def send_json(self, payload: Dict[str, Any]) -> None:
        if self._ser is None:
            raise RuntimeError("Serial belum terhubung.")
        line = json.dumps(payload, separators=(",", ":")) + "\n"
        self._ser.write(line.encode("utf-8"))
        self._ser.flush()

    def close(self) -> None:
        super().close()
        self._stop_evt.set()
        if self._thread is not None:
            self._thread.join(timeout=1.0)
        if self._ser is not None:
            try:
                self._ser.close()
            except Exception:
                pass


class StdlibMqttClient:
    """Minimal MQTT 3.1.1 QoS-0 client menggunakan stdlib socket + threading."""

    def __init__(
        self,
        host: str,
        port: int = 1883,
        client_id: str = "soga-c03-cli",
        username: Optional[str] = None,
        password: Optional[str] = None,
        keepalive: int = 30,
        on_message: Optional[Callable[[str, bytes], None]] = None,
    ) -> None:
        self.host = host
        self.port = port
        self.client_id = client_id
        self.username = username
        self.password = password
        self.keepalive = keepalive
        self.on_message = on_message
        self._sock: Optional[socket.socket] = None
        self._send_lock = threading.Lock()
        self._stop_evt = threading.Event()
        self._rx_thread: Optional[threading.Thread] = None
        self._ping_thread: Optional[threading.Thread] = None
        self._packet_id = 1
        self._suback_evt = threading.Event()

    @staticmethod
    def _encode_str(text: str) -> bytes:
        raw = text.encode("utf-8")
        return struct.pack("!H", len(raw)) + raw

    @staticmethod
    def _encode_rem_len(length: int) -> bytes:
        out = bytearray()
        while True:
            digit = length % 128
            length //= 128
            if length > 0:
                digit |= 0x80
            out.append(digit)
            if length == 0:
                break
        return bytes(out)

    def _read_exact(self, n: int) -> bytes:
        assert self._sock is not None
        chunks = bytearray()
        while len(chunks) < n and not self._stop_evt.is_set():
            chunk = self._sock.recv(n - len(chunks))
            if not chunk:
                raise ConnectionError("Koneksi broker MQTT tertutup.")
            chunks.extend(chunk)
        return bytes(chunks)

    def _read_packet(self) -> Tuple[int, bytes]:
        first = self._read_exact(1)[0]
        mult = 1
        rem_len = 0
        while True:
            b = self._read_exact(1)[0]
            rem_len += (b & 0x7F) * mult
            if (b & 0x80) == 0:
                break
            mult *= 128
            if mult > 128 * 128 * 128:
                raise ValueError("Malformed MQTT remaining length")
        body = self._read_exact(rem_len) if rem_len > 0 else b""
        return first, body

    def _send_raw(self, data: bytes) -> None:
        with self._send_lock:
            if self._sock is None:
                raise ConnectionError("Socket MQTT tidak aktif.")
            self._sock.sendall(data)

    def connect(self, timeout_s: float = 5.0) -> None:
        sock = socket.create_connection((self.host, self.port), timeout=timeout_s)
        sock.settimeout(timeout_s)
        self._sock = sock

        flags = 0x02  # Clean Session
        payload = self._encode_str(self.client_id)
        if self.username is not None:
            flags |= 0x80
            payload += self._encode_str(self.username)
            if self.password is not None:
                flags |= 0x40
                payload += self._encode_str(self.password)

        var_hdr = b"\x00\x04MQTT\x04" + struct.pack("!BH", flags, self.keepalive)
        body = var_hdr + payload
        pkt = b"\x10" + self._encode_rem_len(len(body)) + body
        self._send_raw(pkt)

        pkt_type, resp = self._read_packet()
        if (pkt_type & 0xF0) != 0x20 or len(resp) < 2 or resp[1] != 0:
            rc = resp[1] if len(resp) >= 2 else -1
            raise RuntimeError(f"MQTT CONNACK gagal (rc={rc})")

        self._sock.settimeout(1.0)
        self._stop_evt.clear()
        self._rx_thread = threading.Thread(target=self._rx_loop, daemon=True)
        self._rx_thread.start()
        self._ping_thread = threading.Thread(target=self._ping_loop, daemon=True)
        self._ping_thread.start()

    def subscribe(self, topics: List[str], timeout_s: float = 3.0) -> None:
        pid = self._packet_id
        self._packet_id = (self._packet_id % 65535) + 1
        body = bytearray(struct.pack("!H", pid))
        for t in topics:
            body.extend(self._encode_str(t))
            body.append(0)
        self._suback_evt.clear()
        pkt = b"\x82" + self._encode_rem_len(len(body)) + bytes(body)
        self._send_raw(pkt)
        self._suback_evt.wait(timeout=timeout_s)

    def publish(self, topic: str, payload: bytes) -> None:
        body = self._encode_str(topic) + payload
        pkt = b"\x30" + self._encode_rem_len(len(body)) + body
        self._send_raw(pkt)

    def _rx_loop(self) -> None:
        while not self._stop_evt.is_set() and self._sock is not None:
            try:
                first, body = self._read_packet()
            except socket.timeout:
                continue
            except Exception:
                break

            ptype = first & 0xF0
            if ptype == 0x30:  # PUBLISH
                if len(body) < 2:
                    continue
                tlen = struct.unpack("!H", body[:2])[0]
                idx = 2 + tlen
                if idx > len(body):
                    continue
                topic = body[2:idx].decode("utf-8", errors="replace")
                qos = (first >> 1) & 0x03
                if qos > 0:
                    idx += 2
                msg_bytes = body[idx:]
                if self.on_message is not None:
                    self.on_message(topic, msg_bytes)
            elif ptype == 0x90:  # SUBACK
                self._suback_evt.set()
            elif ptype == 0xD0:  # PINGRESP
                pass

    def _ping_loop(self) -> None:
        interval = max(5.0, self.keepalive / 2.0)
        while not self._stop_evt.wait(timeout=interval):
            try:
                self._send_raw(b"\xC0\x00")
            except Exception:
                break

    def close(self) -> None:
        self._stop_evt.set()
        if self._sock is not None:
            try:
                self._send_raw(b"\xE0\x00")
            except Exception:
                pass
            try:
                self._sock.close()
            except Exception:
                pass
            self._sock = None
        if self._rx_thread is not None:
            self._rx_thread.join(timeout=1.0)


class MqttTransport(BaseTransport):
    def __init__(
        self,
        host: str,
        port: int,
        gh_id: str,
        node_id: str,
        node_num: int,
        username: Optional[str] = None,
        password: Optional[str] = None,
        verbose_rx: bool = False,
    ) -> None:
        super().__init__()
        self.host = host
        self.port = port
        self.gh_id = gh_id
        self.node_id = node_id
        self.node_num = node_num
        self.username = username
        self.password = password
        self.verbose_rx = verbose_rx

        self.topic_cmd = f"gh/{gh_id}/command/water/{node_num}"
        self.topic_params = f"gh/{gh_id}/params/{node_id}"
        self.topic_ack = f"gh/{gh_id}/command/water/{node_num}/ack"
        self.topic_tel = f"gh/{gh_id}/node/{node_num}/telemetry"
        self._client: Any = None
        self._use_paho = False

    def _handle_msg(self, topic: str, payload: bytes) -> None:
        text = payload.decode("utf-8", errors="replace").strip()
        if self.verbose_rx:
            print(f"[MQTT RX] ({topic}) {text}")
        obj = extract_json_from_line(text)
        if obj is not None:
            self.push_rx(obj)

    def connect(self) -> None:
        topics = [self.topic_params, self.topic_ack, self.topic_tel]
        try:
            import paho.mqtt.client as mqtt  # type: ignore

            self._use_paho = True
            cb_api = getattr(mqtt, "CallbackAPIVersion", None)
            if cb_api is not None:
                client = mqtt.Client(cb_api.VERSION2, client_id=f"c03-cli-{int(time.time()) % 100000}")
                def on_msg(_cl, _ud, message):
                    self._handle_msg(message.topic, message.payload)
            else:
                client = mqtt.Client(client_id=f"c03-cli-{int(time.time()) % 100000}")
                def on_msg(_cl, _ud, message):
                    self._handle_msg(message.topic, message.payload)

            if self.username:
                client.username_pw_set(self.username, self.password)
            client.on_message = on_msg
            client.connect(self.host, self.port, keepalive=30)
            client.loop_start()
            for t in topics:
                client.subscribe(t)
            self._client = client
        except ImportError:
            self._use_paho = False
            client = StdlibMqttClient(
                host=self.host,
                port=self.port,
                client_id=f"c03-cli-{int(time.time()) % 100000}",
                username=self.username,
                password=self.password,
                on_message=self._handle_msg,
            )
            client.connect()
            client.subscribe(topics)
            self._client = client

    def send_json(self, payload: Dict[str, Any]) -> None:
        raw = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        if self._use_paho:
            info = self._client.publish(self.topic_cmd, raw)
            info.wait_for_publish(timeout=3.0)
        else:
            self._client.publish(self.topic_cmd, raw)

    def close(self) -> None:
        super().close()
        if self._client is not None:
            if self._use_paho:
                try:
                    self._client.loop_stop()
                    self._client.disconnect()
                except Exception:
                    pass
            else:
                self._client.close()


class SimulateTransport(BaseTransport):
    """Mode simulasi offline untuk latihan / verifikasi skrip CLI."""

    def __init__(self) -> None:
        super().__init__()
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
        self.tank_vol_l = 8.5

    def connect(self) -> None:
        pass

    def _emit_params(self) -> None:
        self.push_rx({"type": "params", "grp": "calib", **self.calib})
        self.push_rx({"type": "params", "grp": "ctrl", **self.ctrl})
        self.push_rx({"type": "params", "grp": "recipe", **self.recipe})

    def send_json(self, payload: Dict[str, Any]) -> None:
        cmd = payload.get("cmd")
        if cmd == "get_params":
            self._emit_params()
            return

        if cmd == "set_param":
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

        if cmd == "stop_test":
            self.push_rx({"type": "dose_test", "event": "aborted", "cmd": "stop_test", "ok": 1})
            return

        if cmd == "test_dose":
            jalur = str(payload.get("jalur", ""))
            target_ml = float(payload.get("target_ml", 0.0))
            mode_req = str(payload.get("mode", "auto"))
            if jalur not in JALUR_CHOICES or target_ml <= 0.0:
                self.push_rx({"type": "dose_test", "event": "error", "ok": 0, "note": "argumen tidak valid"})
                return
            self.push_rx({"type": "dose_test", "event": "started", "jalur": jalur, "target_ml": target_ml, "mode_req": mode_req})
            rate = self.calib[JALUR_RATE_KEY[jalur]]
            used_mode = "time" if (jalur in ("nut_a", "nut_b") or mode_req == "time") else "ultrasonic"
            dur_ms = int(round(((target_ml / 1000.0) / max(0.001, rate)) * 1000.0))
            vol_start = self.tank_vol_l
            est_ml = target_ml if used_mode == "time" else round(target_ml * 1.03, 1)
            if jalur in ("air", "nut_a", "nut_b"):
                self.tank_vol_l += est_ml / 1000.0
            else:
                self.tank_vol_l = max(1.0, self.tank_vol_l - est_ml / 1000.0)
            vol_end = self.tank_vol_l
            h = self.calib["tank_h"]
            area = self.calib["tank_area"]
            dist_start = max(1.0, h - (vol_start * 1000.0) / area)
            dist_end = max(1.0, h - (vol_end * 1000.0) / area)

            def _finish() -> None:
                time.sleep(0.15)
                self.push_rx(
                    {
                        "type": "dose_test",
                        "event": "done",
                        "ok": 1,
                        "jalur": jalur,
                        "mode": used_mode,
                        "end": "target",
                        "target_ml": round(target_ml, 1),
                        "est_ml": round(est_ml, 1),
                        "dur_ms": dur_ms,
                        "rate_lps": round(rate, 4),
                        "vol_start_l": round(vol_start, 3),
                        "vol_end_l": round(vol_end, 3),
                        "dist_start_cm": round(dist_start, 1),
                        "dist_end_cm": round(dist_end, 1),
                    }
                )

            threading.Thread(target=_finish, daemon=True).start()
            return

        if payload.get("siram") == 1:
            def _ack() -> None:
                time.sleep(0.2)
                self.push_rx({"type": "ack", "node": "SOGA-CTRL-01", "status": "DONE", "keterangan": "Siram Air Sukses (Sim)"})

            threading.Thread(target=_ack, daemon=True).start()
            return

        if "auto_mode" in payload:
            self.push_rx({"type": "heartbeat", "status": "STANDBY", "is_auto_mode": int(payload["auto_mode"])})


def prompt_str(prompt: str, default: Optional[str] = None) -> str:
    suffix = f" [{default}]" if default is not None else ""
    try:
        val = input(f"{prompt}{suffix}: ").strip()
    except EOFError:
        return default if default is not None else ""
    return val if val else (default if default is not None else "")


def prompt_float(prompt: str, default: Optional[float] = None, min_val: Optional[float] = None) -> float:
    while True:
        raw = prompt_str(prompt, str(default) if default is not None else None)
        try:
            v = float(raw.replace(",", "."))
        except ValueError:
            print("  Input harus berupa angka.")
            continue
        if min_val is not None and v < min_val:
            print(f"  Nilai minimal {min_val}.")
            continue
        return v


def prompt_int(prompt: str, default: Optional[int] = None, min_val: Optional[int] = None) -> int:
    while True:
        raw = prompt_str(prompt, str(default) if default is not None else None)
        try:
            v = int(raw)
        except ValueError:
            print("  Input harus bilangan bulat.")
            continue
        if min_val is not None and v < min_val:
            print(f"  Nilai minimal {min_val}.")
            continue
        return v


def ensure_csv_header(path: Path, fieldnames: List[str]) -> bool:
    return (not path.exists()) or path.stat().st_size == 0


def append_csv_row(path: Path, fieldnames: List[str], row: Dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    write_hdr = ensure_csv_header(path, fieldnames)
    with path.open("a", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=fieldnames)
        if write_hdr:
            writer.writeheader()
        writer.writerow(row)


def run_get_params(tr: BaseTransport, out_dir: Path, save_file: bool = True) -> Optional[Dict[str, Dict[str, Any]]]:
    tr.clear_rx()
    tr.send_json({"cmd": "get_params"})
    pkts = tr.collect_matching(lambda m: m.get("type") == "params", max_items=3, timeout_s=4.0)
    if not pkts:
        print("[!] Tidak ada balasan params dari STM32.")
        return None

    grouped: Dict[str, Dict[str, Any]] = {}
    for p in pkts:
        grp = str(p.get("grp", "unknown"))
        grouped[grp] = {k: v for k, v in p.items() if k not in ("type", "grp")}

    print("\n--- Konfigurasi Aktif STM32 ---")
    for grp_name in ("calib", "ctrl", "recipe"):
        if grp_name in grouped:
            print(f"  [{grp_name}] {json.dumps(grouped[grp_name])}")

    if save_file:
        out_dir.mkdir(parents=True, exist_ok=True)
        cfg_path = out_dir / f"C03_{today_str()}_config-aktif.json"
        doc = {"captured_at": now_iso(), "groups": grouped}
        cfg_path.write_text(json.dumps(doc, indent=2), encoding="utf-8")
        print(f"  Tersimpan -> {cfg_path}")
    return grouped


def execute_test_dose(
    tr: BaseTransport,
    jalur: str,
    target_ml: float,
    mode_req: str,
    timeout_s: float = 210.0,
) -> Optional[Dict[str, Any]]:
    tr.clear_rx()
    cmd: Dict[str, Any] = {
        "cmd": "test_dose",
        "jalur": jalur,
        "target_ml": round(target_ml, 1),
    }
    if mode_req == "time":
        cmd["mode"] = "time"
    tr.send_json(cmd)
    print(f"-> Dikirim: {json.dumps(cmd)}")

    ack = tr.wait_for(lambda m: m.get("type") == "dose_test", timeout_s=5.0)
    if ack is None:
        print("[!] Tidak ada respon 'started' dalam 5 detik. Menunggu selesai langsung...")
    elif ack.get("event") == "error":
        print(f"[!] Ditolak STM32: {ack.get('note', ack)}")
        return None
    elif ack.get("event") == "done":
        return ack
    elif ack.get("event") == "started":
        print("   Eksekusi berjalan... (Tekan Ctrl+C untuk kirim stop_test darurat)")

    try:
        res = tr.wait_for(
            lambda m: m.get("type") == "dose_test" and m.get("event") in ("done", "aborted", "error"),
            timeout_s=timeout_s,
        )
        if res is None:
            print("[!] Timeout menunggu selesai dari STM32.")
        return res
    except KeyboardInterrupt:
        print("\n[!] Ctrl+C terdeteksi — mengirim stop_test darurat...")
        tr.send_json({"cmd": "stop_test"})
        aborted = tr.wait_for(
            lambda m: m.get("type") == "dose_test" and m.get("event") in ("done", "aborted"),
            timeout_s=5.0,
        )
        return aborted


def menu_dosing_test(tr: BaseTransport, out_dir: Path) -> None:
    print("\n=== UJI PENAKARAN C03 ===")
    jalur = prompt_str("Pilih jalur (air / nut_a / nut_b / out)", "nut_a").lower()
    if jalur not in JALUR_CHOICES:
        print("[!] Jalur harus salah satu dari: air, nut_a, nut_b, out")
        return

    cairan_default = "air" if jalur == "air" else ("air_jalur_" + jalur)
    cairan = prompt_str("Cairan uji (catat 'air' jika jalur A/B diisi air)", cairan_default)
    kategori = prompt_str("Kategori (kalibrasi / validasi)", "validasi").lower()
    if kategori not in ("kalibrasi", "validasi"):
        kategori = "validasi"

    mode_default = "time" if jalur in ("nut_a", "nut_b") else "auto"
    mode_req = prompt_str("Mode takar (auto / time)", mode_default).lower()
    if mode_req not in ("auto", "time"):
        mode_req = mode_default

    target_ml = prompt_float("Target volume (mL)", 100.0 if jalur in ("nut_a", "nut_b") else 1500.0, min_val=1.0)
    ulangan_n = prompt_int("Jumlah ulangan", 3, min_val=1)

    csv_path = out_dir / f"C03_{today_str()}_penakaran_{kategori}.csv"
    fieldnames = [
        "timestamp",
        "kategori",
        "jalur",
        "cairan",
        "target_ml",
        "ulangan",
        "mode",
        "end_reason",
        "durasi_s",
        "est_stm32_ml",
        "aktual_ml",
        "selisih_ml",
        "galat_abs_pct",
        "rate_konfig_lps",
        "rate_terukur_lps",
        "vol_start_l",
        "vol_end_l",
        "dist_start_cm",
        "dist_end_cm",
        "catatan",
    ]

    measured_rates: List[float] = []
    errors_pct: List[float] = []

    for u in range(1, ulangan_n + 1):
        print(f"\n--- Ulangan {u}/{ulangan_n} | Jalur={jalur} Target={target_ml:.1f} mL ---")
        ready = prompt_str("Siapkan wadah ukur lalu tekan Enter untuk mulai (ketik 'batal' untuk berhenti)", "")
        if ready.lower() == "batal":
            break

        res = execute_test_dose(tr, jalur, target_ml, mode_req)
        if res is None:
            retry_opt = prompt_str("Lewati ulangan ini? (y/n)", "n").lower()
            if retry_opt != "y":
                break
            continue

        dur_s = float(res.get("dur_ms", 0)) / 1000.0
        print(
            f"   Hasil STM32: ok={res.get('ok')} mode={res.get('mode')} end={res.get('end')} "
            f"dur={dur_s:.2f}s est={res.get('est_ml')} mL "
            f"(tandon: {res.get('vol_start_l')} -> {res.get('vol_end_l')} L)"
        )

        aktual_ml = prompt_float("Masukkan Volume Aktual gelas ukur (mL)", target_ml, min_val=0.0)
        catatan = prompt_str("Catatan (opsional)", "")

        selisih_ml = aktual_ml - target_ml
        galat_abs_pct = (100.0 * abs(selisih_ml) / target_ml) if target_ml > 0.0 else 0.0
        rate_terukur = ((aktual_ml / 1000.0) / dur_s) if dur_s > 0.0 else 0.0
        if res.get("ok") == 1 and dur_s > 0.0:
            measured_rates.append(rate_terukur)
        errors_pct.append(galat_abs_pct)

        row = {
            "timestamp": now_iso(),
            "kategori": kategori,
            "jalur": jalur,
            "cairan": cairan,
            "target_ml": f"{target_ml:.1f}",
            "ulangan": u,
            "mode": res.get("mode", mode_req),
            "end_reason": res.get("end", res.get("event", "")),
            "durasi_s": f"{dur_s:.3f}",
            "est_stm32_ml": res.get("est_ml", ""),
            "aktual_ml": f"{aktual_ml:.1f}",
            "selisih_ml": f"{selisih_ml:+.1f}",
            "galat_abs_pct": f"{galat_abs_pct:.2f}",
            "rate_konfig_lps": res.get("rate_lps", ""),
            "rate_terukur_lps": f"{rate_terukur:.4f}",
            "vol_start_l": res.get("vol_start_l", ""),
            "vol_end_l": res.get("vol_end_l", ""),
            "dist_start_cm": res.get("dist_start_cm", ""),
            "dist_end_cm": res.get("dist_end_cm", ""),
            "catatan": catatan,
        }
        append_csv_row(csv_path, fieldnames, row)
        print(
            f"   Tersimpan -> Selisih={selisih_ml:+.1f} mL | Galat={galat_abs_pct:.2f}% | "
            f"Laju terukur={rate_terukur:.4f} L/s"
        )

    if errors_pct:
        mean_err = sum(errors_pct) / len(errors_pct)
        print(f"\nRingkasan batch ({len(errors_pct)} ulangan): Rata-rata galat absolut = {mean_err:.2f}%")
        if measured_rates:
            avg_rate = sum(measured_rates) / len(measured_rates)
            param_key = JALUR_RATE_KEY[jalur]
            print(f"Rekomendasi parameter kalibrasi: {param_key} = {avg_rate:.4f} L/s")
        print(f"File bukti: {csv_path}")


def menu_distribution_test(tr: BaseTransport, out_dir: Path) -> None:
    print("\n=== UJI DISTRIBUSI OUTLET C03 ===")
    outlet_cnt = prompt_int("Jumlah outlet terpasang", 15, min_val=1)
    siklus = prompt_int("Nomor siklus", 1, min_val=1)
    pemicu = prompt_str("Pemicu siklus (test_dose / siram)", "test_dose").lower()
    if pemicu not in ("test_dose", "siram"):
        pemicu = "test_dose"

    target_ml = 0.0
    dur_s = 0.0

    if pemicu == "test_dose":
        target_ml = prompt_float("Target total distribusi jalur out (mL)", 3000.0, min_val=1.0)
        mode_req = prompt_str("Mode takar jalur out (auto / time)", "auto").lower()
        prompt_str("Pastikan semua wadah outlet terpasang. Tekan Enter untuk mulai", "")
        res = execute_test_dose(tr, "out", target_ml, mode_req)
        if res is None:
            return
        dur_s = float(res.get("dur_ms", 0)) / 1000.0
        print(
            f"   Selesai: ok={res.get('ok')} mode={res.get('mode')} dur={dur_s:.2f}s "
            f"est={res.get('est_ml')} mL"
        )
    else:
        prompt_str("Pastikan semua wadah outlet terpasang. Tekan Enter untuk kirim siram=1", "")
        tr.clear_rx()
        t0 = time.monotonic()
        tr.send_json({"siram": 1})
        try:
            ack = tr.wait_for(lambda m: m.get("type") == "ack", timeout_s=210.0)
        except KeyboardInterrupt:
            print("\n[!] Ctrl+C terdeteksi — mengirim stop_test...")
            tr.send_json({"cmd": "stop_test"})
            return
        dur_s = time.monotonic() - t0
        if ack is None:
            print("[!] Tidak menerima ACK siram selesai, lanjut catat manual bila fisik sudah selesai.")
        else:
            print(f"   ACK: {ack.get('status')} — {ack.get('keterangan', '')} ({dur_s:.2f}s)")

    siklus_path = out_dir / f"C03_{today_str()}_distribusi-outlet_siklus-{siklus:02d}.csv"
    fieldnames = ["timestamp", "siklus", "outlet", "posisi", "pemicu", "target_total_ml", "durasi_s", "volume_ml", "catatan"]

    volumes: List[float] = []
    for idx in range(1, outlet_cnt + 1):
        posisi = prompt_str(f"Outlet #{idx:02d} posisi/label", f"P{idx:02d}")
        vol = prompt_float(f"Outlet #{idx:02d} volume aktual (mL)", 0.0, min_val=0.0)
        cat = prompt_str(f"Outlet #{idx:02d} catatan (mampet/bocor/ok)", "")
        volumes.append(vol)
        append_csv_row(
            siklus_path,
            fieldnames,
            {
                "timestamp": now_iso(),
                "siklus": siklus,
                "outlet": f"O{idx:02d}",
                "posisi": posisi,
                "pemicu": pemicu,
                "target_total_ml": f"{target_ml:.1f}" if target_ml > 0 else "",
                "durasi_s": f"{dur_s:.2f}",
                "volume_ml": f"{vol:.1f}",
                "catatan": cat,
            },
        )

    total_vol = sum(volumes)
    mean_vol = total_vol / len(volumes)
    min_vol = min(volumes)
    max_vol = max(volumes)
    var = sum((v - mean_vol) ** 2 for v in volumes) / max(1, len(volumes) - 1) if len(volumes) > 1 else 0.0
    stdev = math.sqrt(var)
    cv_pct = (100.0 * stdev / mean_vol) if mean_vol > 0.0 else 0.0
    rekap_catatan = prompt_str("Catatan umum siklus (opsional)", "")

    rekap_path = out_dir / f"C03_{today_str()}_distribusi-outlet_rekap.csv"
    rekap_fields = [
        "timestamp",
        "siklus",
        "jumlah_outlet",
        "pemicu",
        "target_total_ml",
        "durasi_s",
        "total_aktual_ml",
        "rata_rata_ml",
        "min_ml",
        "max_ml",
        "stdev_ml",
        "cv_pct",
        "catatan",
    ]
    append_csv_row(
        rekap_path,
        rekap_fields,
        {
            "timestamp": now_iso(),
            "siklus": siklus,
            "jumlah_outlet": outlet_cnt,
            "pemicu": pemicu,
            "target_total_ml": f"{target_ml:.1f}" if target_ml > 0 else "",
            "durasi_s": f"{dur_s:.2f}",
            "total_aktual_ml": f"{total_vol:.1f}",
            "rata_rata_ml": f"{mean_vol:.2f}",
            "min_ml": f"{min_vol:.1f}",
            "max_ml": f"{max_vol:.1f}",
            "stdev_ml": f"{stdev:.2f}",
            "cv_pct": f"{cv_pct:.2f}",
            "catatan": rekap_catatan,
        },
    )

    print(
        f"\nRingkasan Distribusi Siklus #{siklus:02d}:\n"
        f"  Total={total_vol:.1f} mL | Rata-rata={mean_vol:.1f} mL | "
        f"Min={min_vol:.1f} mL | Max={max_vol:.1f} mL | CV={cv_pct:.2f}%\n"
        f"  Bukti detail : {siklus_path}\n"
        f"  Bukti rekap  : {rekap_path}"
    )


def menu_set_calib(tr: BaseTransport, out_dir: Path) -> None:
    print("\n=== UBAH PARAMETER KALIBRASI (STM32 FLASH) ===")
    for idx, (key, desc, _) in enumerate(EDITABLE_CALIB_KEYS, start=1):
        print(f"  {idx}. {key:<10s} - {desc}")
    sel = prompt_int("Pilih nomor parameter", 1, min_val=1)
    if sel > len(EDITABLE_CALIB_KEYS):
        print("[!] Pilihan tidak valid.")
        return
    key, _, _ = EDITABLE_CALIB_KEYS[sel - 1]
    val = prompt_float(f"Nilai baru untuk {key}", 0.05)
    save_flash = prompt_str("Simpan permanen ke Flash STM32? (y/n)", "y").lower() == "y"

    tr.clear_rx()
    payload = {"cmd": "set_param", key: val, "save": 1 if save_flash else 0}
    tr.send_json(payload)
    res = tr.wait_for(lambda m: m.get("type") in ("cal_result", "params_error"), timeout_s=4.0)
    print(f"  Respon: {res}")
    if res and res.get("ok") == 1:
        run_get_params(tr, out_dir, save_file=True)


def list_serial_ports() -> None:
    try:
        from serial.tools import list_ports  # type: ignore
    except ImportError:
        print("pyserial belum terpasang.")
        return
    ports = list(list_ports.comports())
    if not ports:
        print("Tidak ada port serial terdeteksi.")
        return
    for p in ports:
        print(f"  {p.device} - {p.description}")


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="CLI Pengujian C03 Penakaran & Distribusi Outlet SOGA Farm")
    grp = p.add_mutually_exclusive_group()
    grp.add_argument("--serial", help="Port USB Serial NodeControl_ESP32 (mis. COM5 atau /dev/ttyACM0)")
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
    p.add_argument("--out-dir", default="hasil_c03", help="Folder output CSV/JSON bukti (default: hasil_c03)")
    p.add_argument("--verbose-rx", action="store_true", help="Tampilkan semua pesan mentah yang diterima")
    return p


def main(argv: Optional[List[str]] = None) -> int:
    args = build_arg_parser().parse_args(argv)

    if args.list_ports:
        list_serial_ports()
        return 0

    if args.serial:
        tr: BaseTransport = SerialTransport(args.serial, args.baud, verbose_rx=args.verbose_rx)
        conn_label = f"Serial {args.serial} ({args.baud} bps)"
    elif args.mqtt:
        tr = MqttTransport(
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
        tr = SimulateTransport()
        conn_label = "SIMULASI OFFLINE"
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
    print(f" SOGA C03 Tester — {conn_label}")
    print(f" Output bukti  : {out_dir.resolve()}")
    print(" Tips lapangan : Set auto_mode = 0 sebelum penakaran agar")
    print("                 siklus otomatis tidak menyela pengujian.")
    print("============================================================")

    try:
        while True:
            print(
                "\nMenu Utama:\n"
                "  1. Uji Penakaran per Jalur (test_dose -> CSV)\n"
                "  2. Uji Distribusi Outlet (siklus -> CSV)\n"
                "  3. Ambil & Simpan Konfigurasi Aktif (get_params -> JSON)\n"
                "  4. Ubah Parameter Kalibrasi (set_param + save)\n"
                "  5. Set Mode Kontrol (auto_mode 0=Manual / 1=Otomatis)\n"
                "  6. Stop Darurat (stop_test)\n"
                "  0. Keluar"
            )
            choice = prompt_str("Pilih menu", "0")
            if choice == "1":
                menu_dosing_test(tr, out_dir)
            elif choice == "2":
                menu_distribution_test(tr, out_dir)
            elif choice == "3":
                run_get_params(tr, out_dir, save_file=True)
            elif choice == "4":
                menu_set_calib(tr, out_dir)
            elif choice == "5":
                m = prompt_int("auto_mode (0=Manual, 1=Otomatis)", 0, min_val=0)
                tr.send_json({"auto_mode": 1 if m != 0 else 0})
                print(f"-> auto_mode={1 if m != 0 else 0} dikirim.")
            elif choice == "6":
                tr.send_json({"cmd": "stop_test"})
                res = tr.wait_for(lambda m: m.get("type") == "dose_test", timeout_s=3.0)
                print(f"-> stop_test respon: {res}")
            elif choice == "0" or choice == "":
                break
            else:
                print("[!] Pilihan tidak dikenal.")
    finally:
        tr.close()

    return 0


if __name__ == "__main__":
    sys.exit(main())
