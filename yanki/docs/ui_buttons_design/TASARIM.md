# YANKI düğmeleri: büyütme ölçüleri (öneri, sahibinin onayını bekler)

Yüz koordinatı 1600x900, ekran = yüz x 0.8. **Kutu artık görünen metalin kendisidir** (gölge kutunun dışında kalır); eski "2 / 7 taşma" kuralı kalkar.

| Düğme | Eski kutu | Yeni kutu (x0,y0,x1,y1) | Yazı | Harf arası | Yazı x kayması | Lamba merkezi x |
|---|---|---|---|---|---|---|
| ECHO ONLY | 138,558,261,582 | 80,548,320,592 | 15 | 2.4 | 0 | x1-11 |
| SWELL | 1339,175,1462,206 | 1281,168,1521,210 | 16 | 3.0 | 0 | x1-11 |
| HOLD | 1324,365,1370,389 | 1281,354,1357,390 | 12.5 | 1.0 | -4 | x1-11 |
| CUT | 1376.5,365,1422.5,389 | 1363,354,1439,390 | 12.5 | 1.0 | -4 | x1-11 |
| DUMP | 1429,365,1475,389 | 1445,354,1521,390 | 12.5 | 1.0 | -4 | x1-11 |
| FREEZE | 1339,418,1462,442 | 1281,413,1521,451 | 15 | 2.4 | 0 | x1-11 |
| LOCK OFF | 1300,495,1346,519 | 1281,487,1336.5,526 | 12 | 0.6 | -6 | x1-9 |
| LOCK 1 | 1352,495,1398,519 | 1342.5,487,1398,526 | 15 | 0.8 | -4 | x1-9 |
| LOCK 2 | 1404,495,1450,519 | 1404,487,1459.5,526 | 15 | 0.8 | -4 | x1-9 |
| LOCK 4 | 1456,495,1502,519 | 1465.5,487,1521,526 | 15 | 0.8 | -4 | x1-9 |
| HEADS 1 | 116,750,168,775 | 80,743,156,789 | 17 | 0.8 | -4 | x1-11 |
| HEADS 2 | 174,750,226,775 | 162,743,238,789 | 17 | 0.8 | -4 | x1-11 |
| HEADS 3 | 232,750,284,775 | 244,743,320,789 | 17 | 0.8 | -4 | x1-11 |

Adımlar: END ve HEADS 82, TEMPO LOCK 61.5; düğme arası hep 6. Her grup 240 geniş: sağ sütun 1281-1521 (merkez 1401), sol sütun 80-320 (merkez 200).

**Kayan yazı yok.** REPEATS FADE 222, END / LOOP OPEN 402, BARS 536, ONE HEAD 806 yerinde. "?" aynı.

## Çizim (h = y1 - y0)
- Aynı gümüş tuş resmi. `silver_keys_v2.png` = aynı resim, aynı yerleşim; yalnız metalin kenarındaki delik ve benekler kapatıldı (büyüyünce tırtık görünüyordu).
- Normal: metal kaynakta (10,8)-(154,85), ölçek s = h/77. Kaynak penceresi x 4-162, y 0-98; metal tam kutuya oturur, gölge s ile dışarı taşar.
- Basılı: metal kaynakta (174,20)-(318,92), ölçek s = (h-1)/72, hedef metal y0+3 ile y1+2 arası. Kaynak penceresi x 168-326, y 12-98. Ek 2.5 kaydırma yapılmaz; `Key::paintPanel` içindeki 1.5'lik öteleme de kalkar.
- Üç parça: metalin iki ucundan 14'er kaynak pikseli s ile ölçeklenir (en-boy bozulmaz), yalnız orta uzar.
- Üç parçanın birleşim yerleri cihaz pikseline yuvarlanır ya da tuş önce tek resme çizilir; yoksa ekte ince yeşil dikey çizgi çıkar (şu anki panelde görünüyor).
- Lamba: sağ üst köşe aynı; r 3.2 -> 6 (resim 12x12), merkez y = y0 + 0.34h, basılıda +2.5. Yanıkken altına yumuşak kırmızı hale: rgb(255,70,50), yaklaşık %45, r 6, bulanıklık 2.2.
- Yazı: aynı font (legend, TeX Gyre Heros Bold), aynı renk rgb(40,42,41); büyük harfin ortası y0 + 0.48h (iki oluk arasındaki yüzün ortası), basılıda +2.5.
- Tıklama alanı: kutu + 2, aynı.

## Dosyalar
`yanki_buttons_after.png` (1280x720), `yanki_buttons_before_after.png`, `yanki_buttons_pressed_check.png` (öteki basılı hâller; değer satırları INIT'teki gibi bırakıldı, basılı düğmeyle eşleşmez), `silver_keys_v2.png`.
