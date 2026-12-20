# tesla-2can-firmware

Firmware personnalisé open source (GPL-3.0) pour **LilyGO T-2CAN / Tesla-2CAN V2 (ESP32-S3 double CAN)**. Basé sur [t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock) (v3.30.3) et [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot), avec ajout du **chauffage du volant (`0x294`)** et des **sièges arrière (`0x273`)**, diagnostic BMS en lecture seule et mode exclusif Wi-Fi / BLE.

> ⚠️ **Avertissement**
> Projet destiné uniquement aux tests sur banc, à la revue de code et à la recherche/éducation. Ce firmware envoie des trames directement sur les bus CAN du véhicule. **Ne pas utiliser sur la voie publique.** Vous êtes seul responsable du câblage, de la configuration et de la conformité.
>
> 🔐 **Mot de passe par défaut** : `12345678` (Wi-Fi et authentification BLE). **Modifiez-le dès la première utilisation.**

## Licence et crédits

Le firmware est distribué sous licence **GNU General Public License v3.0** ([LICENSE.txt](LICENSE.txt)). Les polices Geist et Geist Mono sont sous [SIL Open Font License 1.1](fonts/OFL.txt).

- Base amont : [06066060606060/t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock)
- Replay `0x331` sans redémarrage : [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot)
- Référence signaux CAN : [talas9/tesla-can-signal-db](https://github.com/talas9/tesla-can-signal-db) (MIT)
- Référence `0x7FF mux2` : [fengbihe/P4-CAN-nowifi](https://github.com/fengbihe/P4-CAN-nowifi) (GPL-3.0)

Pour la documentation détaillée, voir [README.md](README.md) et [README.en.md](README.en.md).

---

[中文](README.md) · [English](README.en.md)
