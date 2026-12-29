#!/usr/bin/env python3
"""发布全部 RM2027 下行示例，用于本地客户端联调。"""
import argparse
import json
import math
import os
from pathlib import Path
from queue import SimpleQueue
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
BACKEND = ROOT / "RM2027-CustomTerminal-CommunicationBackend"
# 协议 0x0203：米制坐标，原点在红方补给站围挡交点，场地 28m × 15m。
POSITIONS = {
    1: (6.16, 10.05), 3: (10.92, 8.25), 4: (8.96, 4.20), 7: (4.48, 5.85),
    101: (21.84, 4.95), 103: (17.08, 6.75), 104: (19.04, 10.80), 107: (23.52, 9.15),
}
SQUAD = (1, 3, 4, 7)
MAX_HEALTH = {
    1: 200, 3: 150, 4: 150, 7: 400,
    101: 200, 103: 150, 104: 150, 107: 400,
}
OVERRIDES = {
    "GameStatus": dict(current_round=1, total_rounds=3, red_score=2, blue_score=1,
                       current_stage=4, stage_countdown_sec=398, stage_elapsed_sec=22,
                       is_paused=False, game_result=0, end_reason=0),
    "GlobalUnitStatus": dict(base_health=5000, enemy_base_health=4710,
                             base_status=0, enemy_base_status=2,
                             outpost_R_health=700, outpost_B_health=650,
                             robot_health=[150, 80, 120, 350, 180, 115, 75, 330],
                             robot_bullets=[12, 32, 24, 48, 10, 25, 18, 42],
                             total_damage_ally=510, total_damage_enemy=640,
                             total_CP_ally=1520, total_CP_enemy=1620),
    "GlobalLogisticsStatus": dict(remaining_economy=120, total_economy_obtained=480,
                                  tech_level=2, encryption_level=1),
    "GlobalSpecialMechanism": dict(mechanism_id=[3, 5], mechanism_time_sec=[42, -18]),
    "RobotModuleStatus": dict(power_manager=1, rfid=1, light_strip=1, small_shooter=0,
                              big_shooter=1, uwb=1, armor=1, video_transmission=1,
                              capacitor=1, main_controller=1, modular_42mm=0),
    "RobotStaticStatus": dict(max_heat=120, max_buffer_energy=60, level=2),
    "RobotDynamicStatus": dict(current_health=80, current_heat=36.5, remaining_ammo=32,
                               is_out_of_combat=False, current_buffer_energy=48),
    "RobotRespawnStatus": dict(is_pending_respawn=False, current_respawn_progress=0,
                               total_respawn_progress=10, can_free_respawn=False,
                               can_pay_for_respawn=False, gold_cost_for_respawn=60),
    "Event": dict(event_id=1, param="模拟赛况事件"),
    "PenaltyInfo": dict(penalty_type=1, penalty_effect_sec=5, total_penalty_num=1),
}


COMBAT_STATIC = dict(max_heat=120, heat_cooldown_rate=30, max_buffer_energy=60, level=2)


def squad_index(robot_id):
    # 双方客户端均以己方为前四项。
    return SQUAD.index(robot_id % 100)


def combat_status(t):
    """12 秒一轮的本机战斗过程：开火升温、冷却、连续受击、补血补弹。"""
    t %= 12
    firing = min(t, 3.5)
    heat = max(0, 34 * firing - 30 * max(0, t - 3.5))
    health = 150 - (20 if t >= 5 else 0) - (10 if t >= 5.6 else 0) - (60 if t >= 7 else 0)
    if t >= 9.5:
        health = 150
    ammo = 45 if t >= 10.5 else 45 - int(firing * 8)
    return dict(current_heat=heat, current_health=health, remaining_ammo=ammo)


class RespawnDemo:
    """单机演示：存活 6 秒，阵亡 10 秒。只在模拟主循环扣费。"""
    cost = 60
    duration = 10

    def __init__(self, robot_id):
        self.robot_id = str(robot_id)
        self.requests = SimpleQueue()
        self.gold = OVERRIDES["GlobalLogisticsStatus"]["remaining_economy"]
        self.start = None
        self.last_status = None

    def receive(self, topic, data, client_id):
        if (client_id == self.robot_id and topic == "CommonCommand"
                and data.get("cmd_type") == 4 and data.get("param", 0) == 0):
            self.requests.put(time.monotonic())

    def update(self, server, now):
        if self.start is None:
            self.start = now
        death = self.start + 6
        elapsed = now - death
        while not self.requests.empty():
            sent = self.requests.get()
            if death <= sent < death + self.duration and self.gold >= self.cost:
                self.gold -= self.cost
                print(f"买活成功，扣除 {self.cost}，余额 {self.gold}", flush=True)
                self.start = now
                elapsed = -6
                break
        if elapsed >= self.duration:
            print(f"自然复活，余额 {self.gold}", flush=True)
            self.start = now
            elapsed = -6
        dead = elapsed >= 0
        status = dict(is_pending_respawn=dead, current_respawn_progress=max(0, int(elapsed)),
                      total_respawn_progress=self.duration, can_free_respawn=False,
                      can_pay_for_respawn=dead and self.gold >= self.cost,
                      gold_cost_for_respawn=self.cost)
        if status != self.last_status or now - self.last_sent >= 1:
            server.send("RobotRespawnStatus", status)
            server.send("GlobalLogisticsStatus", {**OVERRIDES["GlobalLogisticsStatus"],
                                                  "remaining_economy": self.gold})
            self.last_status = status
            self.last_sent = now
        return dead


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=3333)
    parser.add_argument("--lib", type=Path, help="已编译的 librm2027c.so")
    parser.add_argument("--combat", action="store_true", help="以 10 Hz 循环模拟本机开火、受击和补给")
    parser.add_argument("--respawn", action="store_true", help="模拟阵亡、金币买活和自然复活，包含战斗演示")
    parser.add_argument("--robot-id", type=int, default=3, help="本机机器人 ID，用于同步 --combat 血量/弹量下标")
    args = parser.parse_args()
    if args.respawn:
        args.combat = True
    if not 1 <= args.port <= 65535:
        parser.error("端口必须在 1 到 65535 之间")
    if not 0 < args.robot_id < 200 or args.robot_id % 100 not in SQUAD:
        parser.error("机器人 ID 仅支持 1、3、4、7 及对应蓝方 ID 101、103、104、107")

    library = args.lib or ROOT / "build" / "librm2027c.so"
    if args.lib or library.is_file():
        os.environ["RM2027C_LIB"] = str(library.resolve())
    sys.path.insert(0, str(BACKEND / "python"))
    from rm2027c import Server, messages

    fixture = BACKEND / "tests" / "scenarios" / "all_down.json"
    samples = {step["topic"]: step["data"]
               for step in json.loads(fixture.read_text(encoding="utf-8"))["steps"]}
    downlink = {message.name: message for message in messages() if message.direction == "down"}
    missing = sorted(downlink.keys() - samples.keys())
    if missing:
        parser.error(f"示例缺少消息：{', '.join(missing)}")
    print(f"模拟服务器 {args.host}:{args.port}，已装载 {len(downlink)} 种下行消息", flush=True)

    own_index = squad_index(args.robot_id)
    if args.combat:
        dynamic = {**samples["RobotDynamicStatus"], **OVERRIDES["RobotDynamicStatus"]}
        units = {**samples["GlobalUnitStatus"], **OVERRIDES["GlobalUnitStatus"]}
        units["robot_health"] = units["robot_health"].copy()
        units["robot_bullets"] = units["robot_bullets"].copy()
        dynamic["current_health"] = units["robot_health"][own_index]
        dynamic["remaining_ammo"] = units["robot_bullets"][own_index]

    with Server(args.host, args.port) as server:
        respawn = RespawnDemo(args.robot_id) if args.respawn else None
        if respawn:
            server.on_message(respawn.receive)
        tick = 0
        while True:
            if not server.subscribed_client_count:
                tick = 0
            else:
                for topic, meta in downlink.items():
                    if respawn and topic in ("RobotRespawnStatus", "GlobalLogisticsStatus"):
                        continue
                    if meta.triggered and tick % 10:
                        continue
                    if topic == "RobotPosition":
                        for robot_id, (x, y) in POSITIONS.items():
                            yaw = (tick * 7 + robot_id * 13) % 360
                            server.send(topic, dict(robot_id=robot_id,
                                                    x=x + 0.70 * math.sin(tick / 4),
                                                    y=y, z=0, yaw=yaw))
                        continue
                    sample = {**samples[topic], **OVERRIDES.get(topic, {})}
                    if args.combat and topic in ("RobotDynamicStatus", "GlobalUnitStatus"):
                        continue
                    if topic == "RobotStaticStatus":
                        if args.combat:
                            sample.update(COMBAT_STATIC)
                        for robot_id, maximum in MAX_HEALTH.items():
                            server.send(topic, {**sample, "robot_id": robot_id, "max_health": maximum,
                                                "level": 1 + (robot_id % 3)})
                        continue
                    if topic == "RobotDynamicStatus":
                        sample["current_health"] = OVERRIDES["GlobalUnitStatus"]["robot_health"][own_index]
                        sample["remaining_ammo"] = OVERRIDES["GlobalUnitStatus"]["robot_bullets"][own_index]
                    if topic == "GameStatus":
                        sample["stage_countdown_sec"] = 398 - tick % 399
                        sample["stage_elapsed_sec"] = 22 + tick % 399
                    server.send(topic, sample)
                tick += 1
            if not args.combat:
                time.sleep(1)
                continue
            for _ in range(10):
                if server.subscribed_client_count:
                    now = time.monotonic()
                    dead = respawn and respawn.update(server, now)
                    dynamic.update(combat_status(now - respawn.start if respawn else now))
                    if dead:
                        dynamic.update(current_health=0, current_heat=0)
                    units["robot_health"][own_index] = dynamic["current_health"]
                    units["robot_bullets"][own_index] = dynamic["remaining_ammo"]
                    server.send("RobotDynamicStatus", dynamic)
                    server.send("GlobalUnitStatus", units)
                time.sleep(.1)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
    except RuntimeError as error:
        sys.exit(str(error))
