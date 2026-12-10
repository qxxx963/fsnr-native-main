# Fate/stay night REMASTERED – file formats (reverse engineered)

Target: Steam build `20260122_060518` (app 2396980, depot manifest 773222667354721773),
engine "smash" (fsn2-win64vc14-release.exe) + `fzmedia-win64vc14-release-dynamic.dll` (audio/video).
All multi-byte header fields are **big endian** unless noted.

## 0. Executable

* The native port never runs, ships or modifies game code; it does not use Steam.
  `tools/genkeys.py` only reads static tables from the `.rdata` / `.data` sections of your installed exe.

## 1. FPD archives (`boot.dat`, `smashboot.dat`, `pldep.dat`, `obb/*.bin`)

```
0x00 'FPD\0'
0x04 u32 version (2)
0x08 u64 entry count
0x10 u64 data_base (= end of index)
0x38 index (data_base-0x38 bytes), XOR key[i & 0xffff] (i = offset within index)
     count * { u64 name_off, u64 offset (rel. to data_base), u64 size, u64 raw_size (0 = stored) }
     v>=2: remainder is a zlib stream with NUL terminated UTF-8 names
data: XOR key[(pos within entry) & 0xffff]; if raw_size != 0 -> zlib
```
Key table (64 KiB): static table in `.data` (RVA 0xbce950) XOR'ed in 4096 16-byte blocks with
`MD5(passphrase + BE32(crc_step(i)))` (32-char passphrase in the exe .rdata) (see `FUN_140391f20`, `tools/genkeys.py`).

Later archives override earlier ones; mount order `pack00d..pack12d`, then `patch00d..patch01d`.

## 2. Inner packs (`pack/<name>.dat` + `pack/fileinfo_<name>.txt`)

Plain concatenated files inside an FPD entry. Index lines:
`name::ext::datfile::offset::size::md5::?::scale::isBg::isChar::`
`scale` is the display scale of character sprites (e.g. 1.128125). Names are case-insensitive.
`patch.dat` (patch01d) holds the HD remaster versions and overrides `ex_pack.dat`.

## 3. EPK text tables (`root/data/epk/*.epk`, `root/data/locale/{us,ck}/epk/*.epk`)

```
body (encrypted) | trailer 0x30: [0..16) zero after decrypt, [16..20) BE plain length, [32..48) MD5(body + salt) (salt in the exe .rdata)
```
Cipher: modified Blowfish, ECB on big-endian 32-bit words, key = file basename (without `.epk`):
* P-array initialised with game constants (`P0` in `engine/src/epk.cpp`), S-box words from exe RVA 0xa02ea0 (byte-swapped).
* The 4 S-boxes **overlap** (stored with a 4-word stride): `S_k[j] = m[0x12 + 4k + j]`.
* `F(x) = (S0[a] + S1[b]) ^ S2[c] ^ S3[d]` (XOR instead of the final add).
* Trailing `len % 8` bytes are left untouched.

Plain text format:
```
DAT
id=qid::label=str::text=lstr::
604::$$$message_0002_0000_0000$$$::Right, I need to help Sakura.[lr]::
```

## 4. Scenario

* `root/data/kag/*.ks` – UTF-8 KAG-like scripts. Lines `@tag k=v ...`, `*label|title`, `;comment`,
  text lines are `$$$message_xxxx$$$` placeholders resolved through the EPK tables.
  Macros (`ld`, `bg`, `fadein`, `dash`, ...) are built into the engine, not defined in data.
* `*.fcf` – flowcharts (one per day/route) driving which scene file plays:
  `id;TYPE'id'x1'y1'x2'y2'?'color'?'?'title'...`
  * `SCENE ... 'nOut'edge...'ops` – edge = `nCond:cond...:x:target:route`, cond/op = `flag//op//value`
    (conditions: 0 ==, 1 !=, 2 <, 3 <=, 4 >, 5 >= ; ops: 1 set, 2 add, 3 sub; flags starting with `g` are global)
  * `SELECTER ... 'nChoices'(target'route'$$$flowtext$$$)*`
  * `OUTERLABEL ... 'next flowchart'`, `ROUTE` = drawn edges (`...'from'to`).
  Node `N` plays `<flowchart>-NN.ks`; the prologue plays `プロローグN日目.ks` 1→2→3 then node 0.
* `root/data/fuzz/release/root/resident/KAG*.json` – text layout, colours, voice keys, start scenario.

## 5. FCD audio

```
'FCD\0' u16 version(2) u16 nBlocks u32 headerSize  { u32 type, 12 bytes }*nBlocks   payload
type 1: loop  {start, end, count}
type 2: seed[12] -> payload encrypted
```
Payload is Ogg Vorbis. Encryption (fzmedia `FUN_18003fbf0`): key = `MD5(seed + salt[16 KiB])`
(salt = fzmedia `.data` RVA 0x41b030), same modified Blowfish as EPK but with its own P constants and
S-box table (fzmedia RVA 0x404d60), 16-byte key, ECB, tail untouched.

## 6. Other assets

Images: WebP / PNG. Movies: Ogg Theora (`.ogv`), MKV (opening). GUI: `.gut` XML component trees, `.json`/`.cfg`.
Fonts: OTF/TTF in `root/data/fuzz/release/root/resident/gui/font/`.
