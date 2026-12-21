# tesla-2can-firmware

Firmware personnalisé open source (GPL-3.0) pour **LilyGO T-2CAN / Tesla-2CAN V2 (ESP32-S3 double CAN)**. Basé sur [t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock) (v3.30.3) et [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot), avec ajout du **chauffage du volant (`0x294`)** et des **sièges arrière (`0x273`)**, diagnostic BMS en lecture seule et mode exclusif Wi-Fi / BLE.

> ⚠️ **Avertissement**
> Projet destiné uniquement aux tests sur banc, à la revue de code et à la recherche/éducation. Ce firmware envoie des trames directement sur les bus CAN du véhicule. **Ne pas utiliser sur la voie publique.** Vous êtes seul responsable du câblage, de la configuration et de la conformité.
>
> 🔐 **Mot de passe par défaut** : `12345678` (Wi-Fi et authentification BLE). **Modifiez-le dès la première utilisation.**

## Télécharger le firmware

La [version v1.0.0](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.0) est destinée aux cartes **LilyGO T-2CAN standard / Tesla-2CAN V2** avec ESP32-S3, 16 Mo de mémoire flash et MCP2515. Les cartes T-2CAN-FD (MCP2518) et 3CAN sont incompatibles. Le tableau de bord affiche la version amont `v3.30.3`.

| Usage | Téléchargement direct | Installation |
|---|---|---|
| Première installation ou restauration | [Image complète (16 Mio)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.0/tesla-2can-v2-fullflash-16MB.bin) | Écrire par USB à l’adresse `0x0`. Les réglages et les appairages seront effacés. |
| Mise à jour de ce firmware avec des partitions compatibles | [Image OTA (1,54 Mio)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.0/tesla-2can-v2-ota.bin) | Charger uniquement le fichier OTA dans le panneau de mise à jour du tableau de bord. |

Vérifiez le fichier avec les [sommes de contrôle SHA-256](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.0/SHA256SUMS.txt). Pour la première installation, débranchez les bus CAN du véhicule et testez la carte sur banc.

## Soutenir le projet

Si ce projet vous est utile, vous pouvez soutenir bénévolement sa maintenance sur [Ko-fi](https://ko-fi.com/szkeyang). Ko-fi propose un soutien ponctuel ou mensuel.

## Licence et crédits

Le firmware est distribué sous licence **GNU General Public License v3.0** ([LICENSE.txt](LICENSE.txt)). Les polices Geist et Geist Mono sont sous [SIL Open Font License 1.1](fonts/OFL.txt).

- Base amont : [06066060606060/t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock)
- Replay `0x331` sans redémarrage : [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot)
- Référence signaux CAN : [talas9/tesla-can-signal-db](https://github.com/talas9/tesla-can-signal-db) (MIT)
- Référence `0x7FF mux2` : [fengbihe/P4-CAN-nowifi](https://github.com/fengbihe/P4-CAN-nowifi) (GPL-3.0)

Pour la documentation détaillée, voir [README.md](README.md) et [README.en.md](README.en.md).

---

[中文](README.md) · [English](README.en.md)
