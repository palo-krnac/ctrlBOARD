# Zmeny vo vydaniach

Verzie sa číslujú MAJOR.MINOR.PATCH. Kým je program pred verziou 1.0, MINOR znamená nové funkcie a PATCH opravy; formát súborov sa môže medzi verziami MINOR zmeniť.

## Nevydané

### Jadro
- Model dosky: medené vrstvy, obrys, siete, puzdrá s vývodmi (SMD, s otvorom, montážny otvor), cesty, prekovy, návrhové pravidlá. Dĺžky sú celé nanometre.
- Súbory `.ctrlboard` (doska) a `.ctrllib` (knižnica puzdier) ako čitateľný JSON.
- Jednorazový import puzdier z KiCadu (`.kicad_mod`, celý priečinok `.pretty`) do vlastného formátu.
- Import netlistu zo schémy v KiCade (`.net`): nové súčiastky sa odložia pod dosku, súčiastky na doske ostanú na mieste; hodnoty, polia pre kusovník a siete sa aktualizujú.
- Prepojenosť: ktoré vývody sú spojené a ktoré spoje ešte chýbajú.

### Autorouter
- Routing na mriežke v ôsmich smeroch cez všetky vrstvy, s prekovmi; siete s viacerými vývodmi, vlastná šírka cesty pre sieť.
- Vytrhnutie a nové ťahanie spojov, ktoré prekážajú inému.
- Výsledok vždy dodrží návrhové pravidlá; neprepojený spoj sa vráti s dôvodom.

### Kontrola pravidiel (DRC)
- Izolačná vzdialenosť, skrat, odstup od okraja dosky, meď mimo dosky, šírka cesty, vŕtanie prekovu, chýbajúce spoje.

### Výstupy
- Obrázok dosky v SVG.
- Kusovník (BOM) v CSV: zoskupenie rovnakých súčiastok, výrobca, MPN, dodávateľ, neosadzované súčiastky.
- Súbor pre osadzovací automat v CSV a vo formáte `.pos`, ktorý načíta OpenPnP (horná a dolná strana zvlášť).
- Gerber (RS-274X s atribútmi X2): medené vrstvy, nespájkovacia maska, pasta, obrys dosky.
- Vŕtanie Excellon: pokovené a nepokovené otvory zvlášť.

### MCP
- Server MCP v `ctrlboard-cli mcp` s 27 nástrojmi: doska, pravidlá, knižnica, súčiastky, siete, netlist, ručné cesty, autorouter, DRC, obrázok, výstupy pre výrobu, krok späť.
