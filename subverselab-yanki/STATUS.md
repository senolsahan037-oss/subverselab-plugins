# YANKI: ŞU AN (2 Oca 2027) · buradan başla

**`~/Desktop/subverselab-plugins` bu klasör asıl depo (GitHub senolsahan037-oss/subverselab-plugins), silinmez.** Dal `yanki/1.1.0-yeniden`, her adım push edilir.

**Durum:** 1.1.0 kaynağı kayıp (29 Ara sonrası `~/Desktop/subverselab-plugins` silindi, gönderilmemiş commit'lerle). Taban: GitHub c8edf16 (12 Eki). Referans: KURULU ikili (`~/Library/Audio/Plug-Ins/VST3/YANKI.vst3`, 28 Ara 18:44, dry/wet revizyonlu d74c4a2). `dist/1.1.0/Yanki-1.1.0-macOS.pkg` revizyondan ÖNCE; kurma. Kurulu ikilinin yedeği: `~/Desktop/Eklenti_Son_Surumler_2027-01-02/YANKI/kurulu_ikili_1.1.0_28Ara/`.

**Sahibinin sözü:** "Yankının yeni arayüzü çok iyi zaten sadece butonlar büyüyecek ve butonların tipi değişebilir arayüzde boşluk var zaten alan iyi kullanilabilir". Ableton'da dry/wet eklentiyi sessize düşürüyor (hata, düzeltilmeden sürüm bitmez).

**Yapılacak sıra:** 1) kurulu ikiliden referans (panel, parametreler, ses) 2) motor + dry/wet revizyonu 12 Eki tabanına (kuru hep kalır, MIX yankıyı ekler, ECHO ONLY kuruyu keser), kurulu ikiliyle ses kıyası 3) panel yeniden kurulumu (depo-kaybi raporu beklenir) 4) düğmeler (tasarim-5-6) 5) derleme, önce/sonra.

## Kayıt
- 2 Oca 04:20 depo `~/Desktop/subverselab-plugins`'e yeniden klonlandı, dal `yanki/1.1.0-yeniden`; kaynak Launchpad `01_Products/subverselab-yanki`'ye kopyalandı.
- 2 Oca 04:24 `tools/refshot`: kurulu eklentiyi DAW gibi yükler, parametreleri döker, editörü PNG'ye çizer. `docs/ref_1.1.0/params.txt`: 21 parametre; 12 Eki'den farkı yeni `Echo Only` (20). 1.1.0 ikilisindeki yeni sınıflar: HelpButton, HelpNotes, HoverLine, SwellArc (12 Eki'de yok), BpmWindow yok.
- 2 Oca 05:00 referans panel: `docs/ref_1.1.0/default.png` (kurulu ikiliden, 1280x720). 12 Eki panel: `docs/base_1012/` (ui_snapshot, 1600x900 mantıksal).
- 2 Oca 05:20 ses ölçümü (kurulu 1.1.0 vs 12 Eki, aynı giriş, `tools/refshot/kiyas.py`): 1.1.0'da kuru hep 1.00 (ECHO ONLY: 0), yankı = 2·MIX·seviye (MIX 0.5'te tavan yok; MIX 1 = +6 dB). 12 Eki'de MIX 1'de kuru 0 → "sessize düşüyor" hatası bu.
- 2 Oca 05:35 motor revizyonu 12 Eki tabanına yazıldı (`YankiEngine.h` iki yol, `ECHO_ONLY` parametresi sona eklendi, 21 parametre kurulu ikiliyle aynı ad/aralık). Kıyas (yeni derleme vs kurulu): MIX 0/0.3/0.5/0.75/1 ve ECHO ONLY: kuru birebir, yankı -0.22 dB, korelasyon 0.995 → OK. MOOD 5, 6 OK. MOOD 1–4 (klasik döngü): seviye ≤0.83 dB, ama bant titreşimi (wow/flutter) farklı: yankılar 9–11 örnek kayıyor, korelasyon 0.53–0.72. 1.1.0 klasik döngüde titreşimi değiştirmiş; kaynak olmadan birebir değil.
- selftest: 27 PASS; engine md5 yeni değere alındı; engine_selftest prototip test sesi yok (önceden de eksik).
- 2 Oca 06:10 16 Ara SvlConnect düzenlemeleri (kayittan/yanki, 9/9) tabana eklendi; `Source/SvlConnect.h`, `Source/SvlMarkLink.h` plugin-common'dan kopyalandı; sürüm 1.1.0.
- 2 Oca 06:40 MOOD 1–4 titreşimi (tek kafa, FB 0, 1 kHz sinüs, `tools/refshot/wow.py`): yeniden kurulan = saf 0.500 Hz wow + 6.000 Hz flutter (tam 2 sinüs, kalan 0.02 örnek). Kurulu 1.1.0 = flutter 6.000 Hz aynı genlik (19.4 örnek), wow ~0.49 Hz ama üstünde tohumlu rastgele sürüklenme (0.15–0.9 Hz, ±7 örnek; her çalıştırmada bit bit aynı; 8 sinüsle bile %25 kalıyor). Üretici ve tohum bilinmeden birebir olmaz → korelasyon 0.53–0.72 kalıyor.
- 2 Oca 06:55 dinleme (kör, eşit düzey): `dinle/YANKI_MOOD_3_4_kurulu_1_1_0_ve_yeniden_kurulan_0201_045833.wav`, anahtar aynı klasörde. Giriş: YANKI'nin kendi kuru demo kaydı (site take/dry), -12 dB, OUTPUT -6 dB (ikisinde de kırpılma yok). Karar sahibinin kulağı.
