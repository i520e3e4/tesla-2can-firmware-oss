# tesla-2can-firmware

Firmware personnalisé open source (GPL-3.0) pour **LilyGO T-2CAN / Tesla-2CAN V2 (ESP32-S3 double CAN)**. Basé sur [t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock) (v3.30.3) et [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot), avec ajout du **chauffage du volant** et des **sièges arrière**, diagnostic BMS en lecture seule et mode exclusif Wi-Fi / BLE.

> ⚠️ **Avertissement**
> Projet destiné uniquement aux tests sur banc, à la revue de code et à la recherche/éducation. Ce firmware envoie des trames directement sur les bus CAN du véhicule. **Ne pas utiliser sur la voie publique.** Vous êtes seul responsable du câblage, de la configuration et de la conformité.
>
> 🔐 **Mot de passe par défaut** : `12345678` (Wi-Fi et authentification BLE). **Modifiez-le dès la première utilisation.**

## 📱 Mini-programme WeChat compagnon

En mode BLE uniquement, scannez le code ci-dessous ou recherchez **`陈年老冰的车辆`** dans WeChat pour vous connecter directement en Bluetooth (iOS & Android, sans basculer le Wi-Fi : chauffage volant/sièges arrière, préchauffage batterie et réactivation Wi-Fi en un geste).

<img src="docs/support/wechat-miniprogram-code.jpg" width="200" alt="Mini-programme WeChat : 陈年老冰的车辆">

## Cartes prises en charge et téléchargement du firmware

Vérifiez le modèle de votre carte avant de télécharger. **Ne flashez jamais le firmware d'une carte sur une autre : leurs brochages sont incompatibles.**

| Carte | MCU et contrôleur CAN | Préfixe de fichier | Statut |
|---|---|---|---|
| **LilyGO T-2CAN (standard) / Tesla-2CAN V2** | ESP32-S3 + MCP2515 (16 MHz) | `LilyGO-T2CAN-V2-...` (anciens `v1.0.1`–`v1.0.3` : `tesla-2can-v2-...`) | **Version officielle (recommandée : `v1.0.4`)** |
| **Waveshare ESP32-S3-CAN-2CH** | ESP32-S3R8 + XL2515 (16 MHz) | `Waveshare-2CAN-...` | **Aperçu disponible en `v1.0.4`** (retirer les cavaliers 120 Ω avant connexion au CAN véhicule) |

- **Cartes incompatibles** : T-2CAN-FD (MCP2518) et cartes 3CAN. Le tableau de bord affiche la version amont `v3.30.3`.
- **Protection OTA anti-erreur** : Dès `v1.0.4`, la mise à jour OTA web vérifie l'identifiant matériel et bloque automatiquement tout firmware destiné à une autre carte. Vérifiez toujours le préfixe du fichier avant un flash USB complet (16 Mio).

### Différences entre les versions

| Version | Démarrage initial | Mémoire après redémarrage | Usage recommandé |
|---|---|---|---|
| **[v1.0.4 (Dernière / Recommandée)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.4)** | **STOCK (origine)** | **Mémorise uniquement le mode `AUTO` du volant** ; sièges arrière sur **STOCK** | Recommandée : aperçu Waveshare 2CAN, protection OTA anti-erreur, nommage clair et guide mini-programme WeChat |
| **[v1.0.3](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.3)** | **STOCK (origine)** | **Mémorise uniquement le mode `AUTO` du volant** ; sièges arrière sur **STOCK** | Version précédente (LilyGO T-2CAN V2 ; mise à jour OTA vers `v1.0.4` recommandée) |
| **[v1.0.2](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.2)** | **STOCK (origine)** | **Mémorise uniquement le mode `AUTO` du volant** ; sièges arrière sur **STOCK** | Ancienne version (mise à jour vers `v1.0.4` recommandée) |
| **[v1.0.1 (AUTO au démarrage)](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/tag/v1.0.1)** | **AUTO** | **Aucune écriture NVS** ; chaque redémarrage remet le volant sur **AUTO** (sièges arrière sur **STOCK**) | Pour les utilisateurs qui souhaitent le chauffage volant en `AUTO` à chaque mise sous tension sans configuration |

### Téléchargement direct

| Version / Carte | Image complète (16 Mio, installation / restauration) | Image OTA (~1,55 Mio, mise à jour web) | Sommes SHA-256 |
|---|---|---|---|
| **v1.0.4 · LilyGO T-2CAN V2 (Dernière)** | [LilyGO v1.0.4 Image complète](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/LilyGO-T2CAN-V2-v1.0.4-FULL-16MB.bin) | [LilyGO v1.0.4 Image OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/LilyGO-T2CAN-V2-v1.0.4-OTA.bin) | [v1.0.4 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/SHA256SUMS.txt) |
| **v1.0.4 · Waveshare 2CAN (Aperçu)** | [Waveshare v1.0.4 Image complète](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/Waveshare-2CAN-v1.0.4-FULL-16MB.bin) | [Waveshare v1.0.4 Image OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/Waveshare-2CAN-v1.0.4-OTA.bin) | [v1.0.4 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.4/SHA256SUMS.txt) |
| **v1.0.3 · LilyGO T-2CAN V2** | [v1.0.3 Image complète](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.3/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.3 Image OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.3/tesla-2can-v2-ota.bin) | [v1.0.3 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.3/SHA256SUMS.txt) |
| **v1.0.2 · LilyGO T-2CAN V2** | [v1.0.2 Image complète](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.2 Image OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/tesla-2can-v2-ota.bin) | [v1.0.2 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.2/SHA256SUMS.txt) |
| **v1.0.1 · LilyGO T-2CAN V2** | [v1.0.1 Image complète](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-fullflash-16MB.bin) | [v1.0.1 Image OTA](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/tesla-2can-v2-ota.bin) | [v1.0.1 SHA256SUMS](https://github.com/szkeyang/tesla-2can-firmware-oss/releases/download/v1.0.1/SHA256SUMS.txt) |

Vérifiez les fichiers avec les sommes SHA-256. Pour la première installation, débranchez les bus CAN du véhicule et testez la carte sur banc. Les versions `v1.0.1`–`v1.0.4` (LilyGO T-2CAN V2) partagent le même partitionnement (mise à jour OTA directe).

## Soutenir le projet

Si ce projet vous est utile, vous pouvez soutenir bénévolement sa maintenance sur [Ko-fi](https://ko-fi.com/szkeyang). Ko-fi propose un soutien ponctuel ou mensuel.

## Licence et crédits

Le firmware est distribué sous licence **GNU General Public License v3.0** ([LICENSE.txt](LICENSE.txt)). Les polices Geist et Geist Mono sont sous [SIL Open Font License 1.1](fonts/OFL.txt).

- Base amont : [06066060606060/t2can-universal-unlock](https://github.com/06066060606060/t2can-universal-unlock)
- Replay `0x331` sans redémarrage : [baicyber/t2can-no-reboot](https://github.com/baicyber/t2can-no-reboot)
- Référence signaux CAN : [talas9/tesla-can-signal-db](https://github.com/talas9/tesla-can-signal-db) (MIT)
- Référence configuration chauffage : [fengbihe/P4-CAN-nowifi](https://github.com/fengbihe/P4-CAN-nowifi) (GPL-3.0)

Pour la documentation détaillée, voir [README.md](README.md) et [README.en.md](README.en.md).

---

[中文](README.md) · [English](README.en.md)
