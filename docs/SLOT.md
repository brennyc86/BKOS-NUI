# Elektrische sloten (vanaf 0.2.261229.2; deuren, zones en modi vanaf 0.2.261230.2; kleine borden vanaf 0.2.261230.4)

## Nooit opgesloten (de belangrijkste regel)
Van binnen moet je altijd naar buiten kunnen. Dat rust op vier dingen: **zones expliciet toewijzen aan het
kamerscherm**, de **pincode van de eigenaar**, **fail-safe** (zonder stroom open) en een **mechanische
noodontgrendeling**. Toegang hangt alleen af van de zones die de eigenaar aan een computer toewees, nooit van
op welke computer een slot fysiek is aangesloten: die aansluiting kan los staan van de ruimte (Brendan,
30-12-2026). In detail (vanaf 0.2.261230.5):
1. **Zonder stroom gaat elk slot open** (uitgang UIT = open). Lege accu, storing, firmware die herstart of hangt:
   de deur gaat open. Dat is hardware-gedrag en hangt niet van de software af.
2. **Elk scherm opent de zones die aan zijn computer zijn toegewezen zonder code**, in elke modus, ook op een
   klein scherm (WROOM/CYD). Zet je een klein scherm in een kamer, **wijs dan de zone van die kamer toe aan dat
   scherm** (op de master: SLOTEN > ZONES, of in de webapp: INSTELLINGEN > TOEGANG). Dan kan wie daar zit de
   deur altijd openen, ook als hij zijn code vergeten is.
3. **Niet ingesteld = geen eigen zones**: een computer waaraan (nog) niets is toegewezen, opent alleen zone 0
   (algemeen); voor de rest een code of de pincode van de eigenaar. Ook niet "de deuren die op zijn IO zitten".
4. **Een slave voert zijn eigen fysieke uitgang meteen zelf uit als de beslissing "mag" is** (volgens zijn
   toegewezen zones of met de pincode van de eigenaar), en altijd bij afsluiten. Hij wacht niet op de master;
   de master krijgt de wens erachteraan en houdt de tabel bij. Hapert ESP-NOW, dan werkt de kamerdeur toch.
   Een stand van de master die de wens nog niet kende, zet de deur 3 s lang niet terug. Een wens van een
   **andere** computer voor een deur op deze IO voert de slave alleen uit als de master hem besloten heeft
   (de stand van de master) of als het afsluiten is; nooit op eigen houtje.
5. **Geen master / geen ESP-NOW**: hoort een slave de master 30 s niet (of is hij nooit gekoppeld), dan beslist
   hij zelf over de deuren op zijn IO, met de laatst bekende zones en modus (die bewaart hij, ook na een
   herstart). De pincode van de eigenaar werkt dan op het toestel zelf.
6. **Lege master**: kent de master de zones van een slave niet (nieuw/gewist), dan houdt de slave zijn eigen
   ingestelde zones en meldt ze; de master neemt ze over. Een ingestelde master blijft de baas.
7. **Afsluiten mag altijd**, overal; openen alleen volgens deze regels.

Wat de software niet kan oplossen (hardware, bewust zo opgeschreven):
- Een kamerscherm waaraan de zone van die kamer niet is toegewezen, opent die deur niet zonder code of
  pincode van de eigenaar. Toewijzen is dus de stap die opsluiten voorkomt.
- Een deur die op de IO van een **andere** computer zit, kan alleen open als die computer werkt én bereikbaar is
  (of als de stroom eraf gaat). Sluit de kamerdeur daarom aan op de IO van het scherm in die kamer.
- Een kamer zonder scherm: gebruik een slot dat van binnen altijd mechanisch open kan (klink, noodontgrendeling),
  of geef iemand daar de code via de webapp. BKOS vervangt geen mechanische nooduitgang.

## Kleine schermen (WROOM, CYD 2,8", CYD 4") in een kamer
Prioriteiten (Brendan, 30-12-2026), in deze volgorde gebouwd:
1. **Gekoppeld aan zones en die zonder code openen** (moet): het kleine scherm volgt de zones die de master
   (7-inch) of de webapp aan zijn computer toewees, en opent die zonder code. Zonder toewijzing: alleen zone 0. Het kleine scherm hoeft zelf geen
   beheerscherm te hebben: koppelen gebeurt op de master (SLOTEN > ZONES, met pincode) of in de webapp van de
   master (INSTELLINGEN > TOEGANG).
2. **Veilig zonder master** (moet): zie "Nooit opgesloten" hierboven.
3. **CODE invoeren** (gebouwd): op een deur buiten zijn zones staat CODE; een code van 6 cijfers gaat naar de master,
   de pincode van de eigenaar (4 cijfers) controleert het scherm zelf. Zonder master werkt alleen die pincode.
4. **Modus wisselen** (gebouwd): ZONES-tab, met de pincode van de eigenaar; het scherm vraagt het de master.
5. Niet op het kleine scherm (wel op de 7-inch): codes aanmaken/bewaren, zones per computer instellen, zonenamen
   wijzigen, gastenpagina via de relay. Een klein bord als master of zelfstandig gedraagt zich als ALLE TOEGANG.
   De Pico heeft geen netwerk en blijft ALLE TOEGANG.

## Model in het kort
- **Elke slot-uitgang is een eigen deur of luik.** Eigen naam (in te stellen), eigen stand (open/dicht), los te bedienen.
- **Het nummer in de naam is de zone** (ruimte), niet meer het slotnummer:
  - `**SLOT` = zone 0 = **algemene toegang** tot de boot (bv. de kajuitdeur).
  - `**SLOT_<n>` (n = 1..16) = zone n, bv. `**SLOT_1` = slaapkamer vooronder, `**SLOT_2` = bakskisten.
  - Meer uitgangen met dezelfde naam = meer deuren in dezelfde zone (bv. drie bakskisten `**SLOT_2`).
- Zones krijgen een naam (bv. "Slaapkamer"). Deurnamen en zonenamen staan op de master.
- Uitgang **AAN = dicht**, **UIT = open**: zonder stroom (lege accu, storing, herstart) gaat het slot open (fail-safe).
- Optionele **voeler**: een **ingang** met dezelfde naam, of met `_v` erachter (`**SLOT_v`, `**SLOT_2_v`).
  Ingang actief = de deur zit echt dicht. Zijn er op één computer meer deuren in dezelfde zone, dan hoort de
  1e voeler (laagste kanaal) bij de 1e deur, de 2e bij de 2e, enz. Bevestigt de voeler 5 s na "dicht" niet,
  dan wordt het hangslot rood en komt er een regel in het logboek.

## Wie mag wat
| Wie | Openen | Afsluiten |
|---|---|---|
| Eigenaar: pincode (4 cijfers), webapp als eigenaar, BKOS Online als eigenaar | alles | alles |
| Boordcomputer (scherm van master of slave) | zone 0 + de zones van die computer + wat de **modus** toestaat; de rest met een code | altijd, overal |
| Gebruiker met zijn pincode (4 cijfers, BKOS Offline) | zijn zones en losse sloten, volgens de soort (altijd / periode / aantal keer / alleen afsluiten) | zijn zones en losse sloten |
| Spraak | nooit | ja (deur, zone of alles) |

- Op een boordcomputer zonder toegang tot een deur kun je die toch openen met de **pincode van een gebruiker** die
  die deur mag, of met de **pincode van de eigenaar** (= alles). Die pincode geldt alleen voor die ene actie.
- Te veel foute codes: blokkade per apparaat (dezelfde teller als de pincode) én 10 foute codes binnen 10 min over
  alles samen → 10 min niemand.

## Gebruikers (vanaf 0.2.261230.10, wens Brendan)
- Er zijn geen aparte slotcodes van 6 cijfers meer. Slottoegang hangt aan de **gebruikers van BKOS Offline**: de
  pincodes van 4 cijfers uit CONFIG → BOOT → GASTEN (of webapp INSTELLINGEN → TOEGANG → Gasten pincodes).
  De pincode van de eigenaar opent altijd alles.
- Per gebruiker: **zones** en/of **losse sloten**, plus de soort (altijd / periode / aantal keer / alleen afsluiten)
  en pauze. Een deur mag als zijn zone is aangevinkt óf de deur zelf.
- Twee kanten van dezelfde gegevens (één opslag: `/bkos_gast.csv`, extra kolommen achteraan):
  - per gebruiker: tab **GEBRUIKERS** onder CONFIG → BOOT → SLOTEN, of de knop **SLOTEN** bij een gebruiker in
    GASTEN; in de webapp/app "Toegang per gebruiker" of SLOTEN bij Gasten pincodes;
  - per deur/zone: knop **WIE** (tab SLOTEN per deur, tab ZONES per zone); in de webapp de vinkjes "mag openen"
    onder elke deur en zone.
- In de instellingen zit geen op/afsluiten: dat doe je met de slotknoppen.
- **Omzetten van oude codes** (eenmalig bij de eerste start): een oude code met dezelfde naam als een gebruiker
  (hoofdletters maken niet uit) geeft die gebruiker de zones/soort van de code (heeft hij al toegang, dan komen de
  zones erbij). Codes zonder bijpassende gebruiker vervallen, met een regel in het logboek. Er gaat daarbij niets
  open of dicht. De oude bestanden gaan pas weg als het opslaan gelukt is.
- **Opslag**: de gebruikerspincodes stonden al leesbaar in `/bkos_gast.csv` (de eigenaar ziet ze in GASTEN);
  dat blijft zo. De gehashte opslag van de oude 6-cijferige codes is daarmee vervallen. De rem blijft: per
  apparaat (dezelfde teller als de pincode) en 10 fouten in 10 min over alles samen.

## Pincode van de eigenaar (vanaf 0.2.261231.1)
- De hoofdpincode staat alleen nog als **gezouten hash** in `/bkos_pin.txt` (SHA-256, 8 bytes zout, 1000 rondes;
  `pin_hash.h`). Een oude, leesbare pincode wordt bij de eerste start omgezet; mislukt dat, dan blijft de oude staan
  en werkt alles gewoon (volgende start opnieuw). De webapp, de app (INSTELLINGEN > TOEGANG, pincode wijzigen) en
  BKOS Online controleren de pincode op het toestel, dus daar verandert niets.
- De master stuurt zijn slaves het hash-record (niet meer de pincode). Een slave met oudere firmware kan tot zijn
  update niet als eigenaar openen (hij krijgt "####", niet de standaardpincode 0000). Werk dus alle borden bij.
- Gebruikerscodes (gasten) blijven bewust leesbaar: de eigenaar ziet ze in GASTEN (na zijn pincode) en in de webapp
  als eigenaar, want gasten vragen hun code weleens terug.
- Eerlijk: 4 cijfers zijn 10.000 mogelijkheden; met de hash in handen zijn die op een pc snel geprobeerd. De hash
  zorgt dat de pincode niet zomaar in een bestand, back-up of pakket te lezen is; de rem op het toestel blijft de
  blokkade bij foute pogingen.

## Modi (omschakelen op het toestel, in de webapp of via BKOS Online)
- **ALLE TOEGANG**: elke boordcomputer opent en sluit alles (alleen aan boord, makkelijk).
- **PROFIEL**: kies een gebruiker door zijn pincode in te voeren (of kies hem in de lijst). Alle boordcomputers openen
  dan zonder code wat die gebruiker mag (plus hun eigen zones). Buiten dat profiel blijft een code nodig.
  De pincode van de eigenaar als profiel = alle toegang.
- **STANDAARD**: veel gasten aan boord. Een boordcomputer opent alleen zone 0 en zijn eigen zones; voor de rest elke
  keer een code. Afsluiten kan altijd.
- Modus wisselen vraagt de eigenaar (pincode op het toestel, of ingelogd als eigenaar in de webapp/BKOS Online).

## Bediening
- **Kleuren (vanaf 0.2.261230.6, overal gelijk: statusbalk, overzicht, huispaneel, webapp)**: groen = open,
  rood = dicht, geel = deels open/deels dicht, paars = LET OP (moet dicht, voeler bevestigt het niet).
- **De slotknop (vanaf 0.2.261230.9, overal hetzelfde: huis-/kamerpaneel, uitklappaneel, overzicht, webapp, app)**:
  - **Tik = wissel**: staat er iets open → alles van die knop dicht; is alles dicht → openen. Afsluiten vraagt nooit
    een code.
  - **Openen zonder toegang → meteen het pincodescherm** (zelfde stijl als bij CONFIG): de pincode van de eigenaar
    (4 cijfers) opent alles van die knop, de pincode van een gebruiker (ook 4 cijfers) opent alleen de sloten waar
    die gebruiker toegang toe heeft. Een knop van één slot = alleen dat slot. Kan een deel zonder code al open, dan opent dat meteen en vraagt
    het scherm een code voor de rest ("NOG n MET CODE"). Foute code: "ONJUISTE CODE" in hetzelfde scherm; na te veel
    pogingen "TE VAAK FOUT: WACHT n MIN".
  - **Lang drukken = overzicht**: één grote knop per slot, alleen knoppen (geen invoervelden): hangslot in de
    slotkleur, de naam en rechtsboven een **lampje**: groen = deze computer opent hem zonder code, rood = code nodig.
    Tik = wissel (met pincodescherm als het moet). Beheer (namen, ZONES, CODES) zit onder CONFIG → BOOT → SLOTEN.
- **SLOTEN op het huis-/kamerpaneel (HAVEN)** (vanaf 0.2.261230.10): liggend een **kolom helemaal rechts** over de
  volle hoogte, licht in de themakleur over de foto. Bovenin de groepsknop (ALLES / KAMER) en een knop per slot
  (twee naast elkaar, kleinere symbolen), daaronder **ZONES**: een knop per zone die de sloten van die zone wisselt
  (alleen bij twee of meer zones). Verlichting en apparaten staan links daarvan. Staand/klein bord: een vak bovenaan
  met een rij sloten en een rij zones. Past niet alles, dan als laatste slotknop "+N MEER" (= overzicht).
  Vanaf 0.2.261231.1 is **elke slotknop weer een vierkant met een groot hangslot** (ook de groeps- en zoneknoppen):
  7-inch kolom 180 px breed met 2 knoppen van 81 px naast elkaar, CYD 4" liggend 1 per rij (84 px), kleine borden
  3-4 naast elkaar (59-63 px). Zones krijgen hoogstens de helft van de kolom; de deuren gaan voor.
  De groepsknop werkt op alle sloten van het paneel (HUIS: hele boot, KAMER: de zones van dit scherm); een slave
  stuurt die zones mee naar de master, zodat die precies die deuren schakelt.
- **Hangslot in de statusbalk**: opent het uitklappaneel; de rij SLOTEN (en SLOTEN KAMER) is één slotknop
  (OPENEN als alles dicht is, anders SLUITEN) met hetzelfde lampje.
- **Kamerpaneel en huispaneel**: HAVEN heeft een wisselknop KAMER | HUIS in de statusbalk. HUIS = alles in de
  boot en op alle schermen gelijk. KAMER = de ruimte van dit scherm, per scherm in te stellen (tegel
  "+ KAMER INSTELLEN", pincode zoals CONFIG): welke lampgroepen en apparaten. De **sloten van een kamer** zijn de
  deuren in de zones die de eigenaar aan die computer gaf (zone 0 niet). Dat is bewust geen eigen lijstje: zo
  kan de kamer nooit meer of minder deuren tonen dan hij zonder code mag openen, en blijft "nooit opgesloten"
  op één plek geregeld. Een computer zonder zones heeft geen kamerslot (de sloten staan dan op HUIS).
- **Webapp (BKOS Offline) en app (BKOS Online)**, tab HUIS: hetzelfde vak SLOTEN met knop OVERZICHT. Tik op een
  slotknop = wissel; zonder toegang een pincodevenster (4 cijfers: eigenaar of gebruiker; lokaal log je daarmee
  in, via internet blijft hij voor die sessie bewaard). Op een breed scherm staat SLOTEN als kolom rechts, met
  daaronder de zoneknoppen. Lang drukken of OVERZICHT = dezelfde knoppen met lampjes per slot. Het lampje volgt de login:
  eigenaar groen, met een code groen voor de sloten van die code.
- **ZONES** (7-inch): modus kiezen, zones een naam geven, per boordcomputer aanvinken welke zones hij zonder code
  opent, WIE per zone. **GEBRUIKERS** (7-inch): per gebruiker zones, losse sloten, soort, pauze; met PROFIEL kies je
  die gebruiker direct als profiel.
- Webapp (INSTELLINGEN → TOEGANG, eigenaar): deurnamen, zonenamen, wie mag per deur/zone, zones per computer,
  toegang per gebruiker. In het slot-venster
  (hangslot in de kop) kiest de eigenaar de modus.
- Generieke wegen (IO-tab, paneelknop, Lua, IO-actie) kunnen een slot fysiek niet schakelen: alleen de slotlogica
  bepaalt de uitgang (`io_drijf_hoog()` → `slot_drijf()`). De IO-tab volgt de regels van een boordcomputer.

## Keuzes die ik zelf maakte (ter controle)
1. **"Computer" = een boordcomputer met scherm** (master of slave). Een telefoon/webapp is geen computer: daar
   werkt de eigenaar-inlog (alles) of een gebruikerscode. Ook in ALLE TOEGANG heeft een telefoon zonder inlog
   dus geen toegang (de hotspot is open).
2. **Zone 0 (algemeen) opent elke boordcomputer altijd**, in elke modus. Een gebruikerscode krijgt zone 0 alleen
   als je hem aanvinkt (standaard: alle zones).
3. **Profiel volgt de regels van die code**: verloopt de periode of is "aantal keer" op, dan valt het profiel weg
   (terug naar de eigen zones). Openen via het profiel telt mee bij "aantal keer". Een code met "alleen afsluiten"
   als profiel geeft geen extra openingen. Wis je de code, dan gaat de modus terug naar STANDAARD.
4. **Code op een boordcomputer geldt voor één actie**, niet als login.
5. **Afsluiten via een code (webapp/internet)** blijft beperkt tot de zones van die code; op een boordcomputer mag
   afsluiten altijd en overal.
6. **De pincode van de eigenaar** die je op een slave intikt, wordt eerst op die slave zelf gecontroleerd (zijn
   eigen pincode); klopt die niet, dan controleert de master hem (de pincode van de master).
7. Deuren krijgen een vast nummer (1..24) in een tabel op de master; dat nummer gebruiken webapp en relay.
   Een nieuwe deur neemt de stand over die er fysiek staat (een dichte deur gaat niet open omdat hij nieuw is).
8. **Oude instellingen** (0.2.261229.2/.3) worden omgezet: oude slotnamen worden zonenamen, oud slot 1
   (`**SLOT` en `**SLOT_1`) wordt zone 0 én 1 in bestaande codes, dichte sloten blijven dicht.
9. **WROOM/CYD** (vanaf 0.2.261230.4): als slave van een 7-inch-master volgen ze de zones en de modus, openen ze
   hun zones zonder code, kun je CODE intikken en de modus wisselen. Codes aanmaken en zones instellen alleen op
   de 7-inch (of zijn webapp). Een klein bord als master/zelfstandig = ALLE TOEGANG. Pico: altijd ALLE TOEGANG.
10. **Nog niet ingestelde computer** = geen eigen zones (alleen zone 0), net als in 0.2.261230.2/.3. In beta
    0.2.261230.4 opende hij de zones van de deuren op zijn eigen IO; dat is in 0.2.261230.5 teruggedraaid
    (Brendan: de fysieke aansluiting zegt niets over de ruimte). De markering "niet ingesteld" bestaat nog
    alleen om na een lege master de zones van een slave terug te krijgen.

## Netwerk (master/slave)
- De master beslist en bewaart codes, modus, zones per computer en de deurtabel. Hij stuurt elke 3 s (en meteen na
  een wijziging) de stand, modus en zones naar de slaves, en de namen in delen.
- Een slave vraagt de master (ook met een ingetikte code). Zijn eigen deuren schakelt hij meteen zelf als het mag.
  Hoort hij de master 30 s niet, dan beslist hij zelf, maar alleen over zijn eigen deuren (met de laatst bekende
  zones/modus, of de pincode van de eigenaar).
- Zones per computer gaan met een markering "nog niet ingesteld" mee (bit 31). Een slave die van de master
  "niet ingesteld" hoort terwijl hij zelf ingestelde zones heeft, houdt ze en stuurt ze (pakket 0x16) naar de master.
- **Let op**: ESP-NOW tussen de boordcomputers is niet versleuteld (dat was al zo voor alle IO). Een code die je op
  een slave intikt, gaat daardoor leesbaar door de lucht naar de master; en wie ESP-NOW-pakketten kan nabootsen,
  kan zich voordoen als slave. Voor de zones is dit een bekende zwakte; versleutelen van ESP-NOW is een aparte taak.

## Toegang voor anderen via internet
- Relay-route `/slot?boot=<id>` (gastenpagina): pincode van 4 cijfers invoeren, de deuren van die gebruiker bedienen.
  Vraagt een relay-update (`server/relay/worker.js`, test `server/relay/test/slot_test.mjs`).
- Eigenaar via Online connect (Google, niveau eigenaar) kan alles (ook de modus) zonder relay-update.

## Spraak
Alleen **afsluiten** ("doe de deur op slot", "slaapkamer afsluiten" = alle deuren in die zone). Openen via spraak
wordt geweigerd: een spraakopdracht is niet aan een persoon gebonden en wordt niet bevestigd.
