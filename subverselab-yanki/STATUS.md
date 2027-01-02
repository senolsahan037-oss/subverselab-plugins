# YANKI: ŞU AN (2 Oca 2027) · buradan başla

**Durum:** 1.1.0 kaynağı kayıp (29 Ara sonrası `~/Desktop/subverselab-plugins` silindi, gönderilmemiş commit'lerle). Taban: GitHub c8edf16 (12 Eki). Referans: KURULU ikili (`~/Library/Audio/Plug-Ins/VST3/YANKI.vst3`, 28 Ara 18:44, dry/wet revizyonlu d74c4a2). `dist/1.1.0/Yanki-1.1.0-macOS.pkg` revizyondan ÖNCE; kurma. Kurulu ikilinin yedeği: `~/Desktop/Eklenti_Son_Surumler_2027-01-02/YANKI/kurulu_ikili_1.1.0_28Ara/`.

**Sahibinin sözü:** "Yankının yeni arayüzü çok iyi zaten sadece butonlar büyüyecek ve butonların tipi değişebilir arayüzde boşluk var zaten alan iyi kullanilabilir". Ableton'da dry/wet eklentiyi sessize düşürüyor (hata, düzeltilmeden sürüm bitmez).

**Yapılacak sıra:** 1) kurulu ikiliden referans (panel, parametreler, ses) 2) motor + dry/wet revizyonu 12 Eki tabanına (kuru hep kalır, MIX yankıyı ekler, ECHO ONLY kuruyu keser), kurulu ikiliyle ses kıyası 3) panel yeniden kurulumu (depo-kaybi raporu beklenir) 4) düğmeler (tasarim-5-6) 5) derleme, önce/sonra.

## Kayıt
- 2 Oca 04:20 depo `~/Desktop/subverselab-plugins`'e yeniden klonlandı, dal `yanki/1.1.0-yeniden`; kaynak Launchpad `01_Products/subverselab-yanki`'ye kopyalandı.
- 2 Oca 04:24 `tools/refshot`: kurulu eklentiyi DAW gibi yükler, parametreleri döker, editörü PNG'ye çizer. `docs/ref_1.1.0/params.txt`: 21 parametre; 12 Eki'den farkı yeni `Echo Only` (20). 1.1.0 ikilisindeki yeni sınıflar: HelpButton, HelpNotes, HoverLine, SwellArc (12 Eki'de yok), BpmWindow yok.
