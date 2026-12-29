#include "match_rules.h"
#include <cstdio>

int main() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char *name) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", name);
            ++failures;
        }
    };
    using namespace match_rules;
    check(validQuantity(10, true, false) && !validQuantity(9, true, false), "17mm local");
    check(validQuantity(1, false, false) && !validQuantity(0, false, false), "42mm local");
    check(validQuantity(200, true, true) && !validQuantity(150, true, true), "17mm remote");
    check(validQuantity(10, false, true) && !validQuantity(9, false, true), "42mm remote");
    check(alignedAmmoQuantity(150, true, true) == 100, "17mm remote rounds down");
    check(alignedAmmoQuantity(50, true, true) == 100, "17mm remote minimum");
    check(alignedAmmoQuantity(150, true, false) == 150, "17mm local preserves valid amount");
    check(alignedAmmoQuantity(19, false, true) == 10, "42mm remote rounds down");
    check(ammoCap(true) == 1000 && ammoCap(false) == 100, "team ammo caps");
    check(ammoGoldCost(10, true, false) == 10, "17mm local gold");
    check(ammoGoldCost(100, true, true) == 150, "17mm remote gold");
    check(ammoGoldCost(1, false, false) == 10, "42mm local gold");
    check(ammoGoldCost(10, false, true) == 150, "42mm remote gold");
    check(ammoGoldCost(100, false, false) == 1000, "42mm full local quota gold");
    check(ammoGoldCost(9, true, false) < 0 && ammoGoldCost(0, true, false) < 0, "invalid gold");
    for (bool small : {false, true}) {
        for (bool remote : {false, true}) {
            for (int qty = 0; qty <= 1000; ++qty) {
                const int aligned = alignedAmmoQuantity(qty, small, remote);
                check(aligned <= 1000 && validQuantity(aligned, small, remote), "legal after toggle");
                check(!validQuantity(qty, small, remote) || aligned == qty, "valid quantity unchanged");
            }
        }
    }
    check(!remoteAmmoAllowed({{"canRemoteAmmo", true}}), "missing combat status");
    check(!remoteAmmoAllowed({}), "missing status");
    check(!remoteAmmoAllowed({{"isOutOfCombat", true}}), "missing permission");
    check(!remoteAmmoAllowed({{"isOutOfCombat", false}, {"canRemoteAmmo", true}}), "in combat");
    check(!remoteAmmoAllowed({{"isOutOfCombat", true}, {"canRemoteAmmo", false}}), "denied");
    check(remoteAmmoAllowed({{"isOutOfCombat", true}, {"canRemoteAmmo", true}}), "allowed");
    check(buffName(1, 50) == "攻击增益" && buffValue(1, 50) == "50%", "attack");
    check(buffName(2, 10) == "防御增益" && buffName(2, -10) == "易伤" &&
          buffValue(2, -10) == "-10%", "signed defense");
    check(buffName(3, 5) == "热量冷却" && buffValue(3, 5) == "5/s", "cooldown");
    check(buffName(4, 20) == "底盘功率" && buffValue(4, 20) == "20%", "power");
    check(buffName(5, 30) == "回血增益" && buffValue(5, 30) == "30%", "healing");
    check(buffName(6, 100) == "可兑换弹量" && buffValue(6, 100) == "100发", "ammo");
    check(buffName(7, 1) == "跨越预备", "terrain");
    return failures ? 1 : 0;
}
