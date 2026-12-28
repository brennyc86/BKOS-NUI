# De boot bedienen met Siri

Je maakt op je iPhone één opdracht **Boot**. Daarna gaat het zo:

> Jij: "Hé Siri, Boot"
> Siri: "Wat moet de boot doen?"
> Jij: "Lampen salon rood"
> Siri: "Salon is rood."

De Bootcomputer is de hub. Hij kent de namen van je lampen en apparaten zelf.
Komt er een apparaat bij, dan werkt het meteen met de naam uit de IO-instellingen.
Je hoeft niets aan de opdracht of de software te veranderen.

## Wat je kunt zeggen

**Alle binnenlampen**

| Je zegt | Wat er gebeurt |
|---|---|
| lampen aan | alle binnenlampen aan |
| lampen uit, alles uit | alle binnenlampen uit |
| lampen wit, alle verlichting rood | alle binnenlampen aan, in die kleur (losse groepskleuren vervallen) |

**Eén lampgroep** (de naam uit CONFIG → BOOT → LAMPEN)

| Je zegt | Wat er gebeurt |
|---|---|
| lampen salon aan | groep Salon aan |
| lampen vooronder wit | groep Vooronder aan, wit; de andere lampen blijven zoals ze zijn |
| licht kajuit uit | groep Kajuit uit |
| lamp 3 aan | groep 3 (als die nog geen naam heeft) |

Wit of rood bij één groep geldt alleen voor die groep. Zo kan het vooronder wit zijn
terwijl de salon rood blijft (handig 's nachts onderweg). Op het scherm en in de webapp
doe je hetzelfde door een lampgroep **lang ingedrukt** te houden.
Kies je daarna de kleur voor alles ("alle lampen rood", "licht wit", of WIT/ROOD op het
scherm), of wisselt de kleur vanzelf (AUTO bij zonsondergang, andere vaarmodus), dan zijn
alle lampen weer gelijk.

**Vaarmodus**

| Je zegt | Wat er gebeurt |
|---|---|
| vaarmodus zeilen, zeilen | ZEILEN |
| vaarmodus motor, op de motor varen | MOTOR |
| haven, vaarmodus anker | HAVEN, ANKER |
| vaarmodus automatisch | de vaarmodus wisselt weer zelf (AUTO aan) |

Alleen de modi die bij je boottype horen. Een motorboot heeft geen ZEILEN.

**Apparaten** (elke uitgang, met de naam uit de IO-instellingen)

| Je zegt | Wat er gebeurt |
|---|---|
| tv aan, televisie uit | uitgang **tv** |
| usb uit | uitgang **USB** |
| 230 volt aan, omvormer aan, stopcontact uit | uitgang **230** |
| deklicht aan | uitgang **E_dek** |
| koelkast uit | uitgang **koelkast** (als die bestaat) |

Hoofdletters, `**` en `E_` maken niet uit. Ook "lampen", "licht" of "verlichting"
mag je erbij zeggen of weglaten. Woorden als "zet", "doe", "de", "het", "alsjeblieft"
worden overgeslagen. Dus "zet de tv aan alsjeblieft" werkt ook.

Apparaten kunnen alleen **aan** of **uit**.

## Wat nooit kan

- **Ingangen.** Die worden nooit aangestuurd. Motor en dynamo zijn ingangen, dus die ook niet.
- Uitgangen die de Bootcomputer zelf stuurt: navigatieverlichting (`**L_...`),
  de lampkanalen (`**IL_...`) en de vaarmodus-relais (`**haven`, `**zeilen`, `**motor`, `**anker`).
  Bedien die via "lampen ..." en "vaarmodus ...".

## Een apparaat uitzetten voor spraak

Elke andere uitgang mag standaard via spraak: ook de marifoon, de stuurautomaat, een lier
of het anker. Spraak zet zo'n apparaat alleen aan of uit, het bedient het niet.

Wil je een uitgang niet via spraak kunnen schakelen:

1. CONFIG → IO CONFIG, tik op de uitgang.
2. Bij **VIA SPRAAK** kies je **NEE**. Tik op **OPSLAAN**.

Siri zegt dan: "Lier staat uit voor spraak."
De keuze hoort bij de naam. Heb je twee uitgangen die hetzelfde heten, dan geldt hij voor allebei.
Zet de keuze op de Bootcomputer die online is (die ontvangt de opdracht).

## Eén keer klaarzetten

1. Op de Bootcomputer: **CONFIG → TOEGANG → SMARTHOME** aanzetten.
   Staat dit uit, dan doet de boot niets, wat Siri ook vraagt.
2. Ook daar: **ONLINE TOEGANG** aan (nodig voor bediening via internet).
3. Open **BKOS Online connect** op je telefoon en log in met Google.
4. Tik onder je boot op **spraakbediening**.
5. Tik op **Aanzetten** en daarna op **Nieuwe sleutel**.
6. Tik op **Kopiëren**. Bewaar de sleutel goed (bijvoorbeeld in je wachtwoorden).
   Hij wordt maar één keer getoond.

## De opdracht "Boot" maken

1. Open de app **Opdrachten**. Tik rechtsboven op **+**.
2. Voeg de taak **Vraag om invoer** toe (in het Engels: *Ask for Input*).
   - Vraag: `Wat moet de boot doen?`
   - Soort: **Tekst**.
3. Voeg de taak **URL-inhoud ophalen** toe (*Get Contents of URL*).
   - URL: `https://bkos-relay.brennycc86.workers.dev/spraak`
   - Tik op het pijltje. **Methode**: **POST**.
   - **Headers** → Voeg nieuwe header toe:
     sleutel `Authorization`, waarde `Bearer ` en dan je sleutel (spatie na Bearer).
   - **Verzoek-body**: **JSON**. Voeg een veld toe van het soort **Tekst**:
     sleutel `zin`, waarde: kies de variabele **Gevraagde invoer**.
4. Voeg de taak **Spreek tekst uit** toe (*Speak Text*), met de variabele **Inhoud van URL**.
5. Noem de opdracht **Boot**. Klaar.

Zeg nu: "Hé Siri, Boot". Siri vraagt wat de boot moet doen. Zeg je opdracht.

Liever één vaste zin zonder vraag? Maak dan een opdracht met alleen **URL-inhoud ophalen**
(methode GET, dezelfde header) en een vaste link, bijvoorbeeld:
`https://bkos-relay.brennycc86.workers.dev/spraak?zin=lampen%20uit`
(`%20` is een spatie). Noem hem bijvoorbeeld **Lampen uit** en voeg **Spreek tekst uit** toe.
Opdrachten uit de eerste versie (`?c=licht-wit`, `?c=tv-aan`) blijven werken.

## Wat de antwoorden betekenen

| Siri zegt | Wat er is |
|---|---|
| Salon is rood. / Tv is aan. / Vaarmodus is nu zeilen. | Gelukt. |
| Ik ken geen lampen ... / Ik ken geen ... op deze boot. | Die naam bestaat niet. Kijk hoe de lampgroep of uitgang heet. |
| ... staat uit voor spraak. | Bij die uitgang staat VIA SPRAAK op NEE. Zet hem op JA in IO CONFIG. |
| ... is een ingang. | Ingangen (ook motor en dynamo) worden nooit geschakeld. |
| ... kan niet via spraak. | Een ingang of iets wat de Bootcomputer zelf stuurt. |
| ... kan alleen aan of uit. | Wit of rood gezegd bij een apparaat. |
| Zeg erbij: aan, uit, wit of rood. | Siri hoorde een naam maar geen actie. |
| Dat heb ik niet verstaan. / Ik hoorde geen opdracht. | Probeer het nog eens. |
| Deze boot heeft geen vaarmodus ... | Die modus hoort niet bij je boottype. |
| De boot is nu niet online. | De Bootcomputer heeft geen internet of ONLINE TOEGANG staat uit. |
| Smarthome staat uit op de boordcomputer. | Zet CONFIG → TOEGANG → SMARTHOME aan. |
| Spraakbediening staat uit in BKOS Online connect. | Zet hem aan bij spraakbediening in de app. |
| Sleutel klopt niet. | Sleutel verkeerd overgenomen of ingetrokken. Maak een nieuwe. |
| De boot antwoordt niet. | Oude software op de Bootcomputer, of hij is net bezig met opstarten. |
| Te veel opdrachten, wacht even. | Meer dan 20 opdrachten in een minuut. |

## Stoppen of sleutel kwijt

- Even niet: zet spraakbediening **uit** in de app. Alles wordt dan geweigerd.
- Sleutel kwijt of telefoon kwijt: tik op **Nieuwe sleutel** of **Sleutel intrekken**.
  De oude sleutel werkt meteen niet meer. Zet daarna de nieuwe sleutel in je opdracht.
- Op de boot zelf: CONFIG → TOEGANG → SMARTHOME **uit**. Dat wint altijd.

## Aan boord zonder internet

Zit je telefoon op de wifi van de boot, dan kan het ook zonder internet.
Maak dezelfde opdracht **Boot**, maar met:

- URL: `http://bkos.local/smarthome`
- geen header, maar in de JSON-body twee velden: `zin` (Gevraagde invoer) en
  `k` (de **lokale sleutel**).

Of een vaste link: `http://bkos.local/smarthome?zin=lampen%20uit&k=` en dan de lokale sleutel.

- De lokale sleutel staat op de Bootcomputer bij CONFIG → TOEGANG (regel SLEUTEL,
  alleen te zien na de pincode). Streepjes mag je weglaten.
- Tik je op die regel, dan komt er een nieuwe lokale sleutel en werkt de oude niet meer.
- Na 5 foute sleutels gaat de lokale ingang een minuut dicht.

De lokale sleutel en de sleutel uit de app zijn twee verschillende sleutels.
