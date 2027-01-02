# Datasheets

These files are copies of vendor documents, and one picture of the board. They are here as a courtesy to a person who has this board. Vendors move and delete the documents of old parts, and a link that does not work is of no use. If a vendor link works, use the document at that link, because it can be newer.

| File | Document | Pages | Source |
|---|---|---|---|
| `omnivision-ov3660-datasheet.pdf` | OmniVision OV3660 camera sensor, preliminary specification 1.3, 2011 | 165 | [robu.in](https://robu.in/wp-content/uploads/2022/09/1359733-OV3660_CSP3_DS_1.3_sida.pdf), a distributor. [Seeed Studio](https://files.seeedstudio.com/wiki/SeeedStudio-XIAO-ESP32S3/res/OV3660_datasheet.pdf) also has an OV3660 datasheet. |
| `espressif-esp32-s3-wroom-1-datasheet.pdf` | Espressif ESP32-S3-WROOM-1 module, version 1.8 | 53 | [Espressif](https://documentation.espressif.com/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf) |
| `espressif-esp32-s3-datasheet.pdf` | Espressif ESP32-S3 chip, version 2.2 | 87 | [Espressif](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf) |
| `wch-ch340-datasheet.pdf` | WCH CH340 USB serial bridge, version 3D | 17 | [WCH](https://www.wch-ic.com/downloads/CH340DS1_PDF.html). Open this page in a browser, because it needs JavaScript. |
| `GOOUUU ESP32-S3-CAM.jpg` | Picture of the front and the back of the GOOUUU ESP32-S3-CAM. The board of this project has the same radio module and antenna socket, but the label V1.5 and a different camera. | 1 | [profharris](https://github.com/profharris/GOOUUU-Tech-ESP32-S3-CAM-Expansion-Board), file `images/1. GOOUUU ESP32-S3-CAM.jpg`, MIT license |

The ESP32-S3 technical reference manual has more than 1500 pages, so it is not copied here. It is available from [Espressif](https://www.espressif.com/sites/default/files/documentation/esp32-s3_technical_reference_manual_en.pdf).

No public OV3660 link from OmniVision was found. A schematic of this board type, without a version, is in [zhuhai-esp/ESP32-S3-Goouuu-Cam](https://github.com/zhuhai-esp/ESP32-S3-Goouuu-Cam). That project has no license, so the schematic is not copied here.

To make sure that the files did not change, run this command from the project directory:

```bash
sha256sum -c docs/SHA256SUMS
```

## Copyright and disclaimer

The picture has the source and the license in the table. The rest of this section is about the documents.

The copyright in each document belongs to its vendor: OmniVision, Espressif or WCH. The vendors did not give permission for these copies. The license of this repository does not apply to these files. This repository claims no license for them and grants none to you.

The copies are complete and unmodified. They are published in good faith as fair use, for a non-commercial purpose: to keep this hardware usable when the vendor documents are no longer available. Fair use is a judgment, not a permission, and no court examined this case.

The documents have no warranty. They can contain errors or be out of date.

## Removal on request

If you hold the copyright in one of these documents and do not want it here, open an issue or contact the owner of the repository. The file will be removed promptly. The source link will stay.
