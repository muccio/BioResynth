# Manuale Utente — BioResynth

**BioResynth** è un sintetizzatore polifonico di risintesi bioacustica (VST3, AU e Standalone per macOS Universal e Windows x64). Analizza campioni audio o catture live di 3 secondi estraendone il "DNA acustico" (frequenza fondamentale $f_0$, spettro armonico a 16 parziali, sub-armoniche non lineari, inviluppo impulsivo di Hilbert, curve macro di intonazione/ampiezza, pendenza del rumore e picchi formantici) e lo trasforma immediatamente in uno **strumento musicale polifonico a 8 voci** centrato su **C3**.

---

## 1. Installazione

Scarica l'archivio della release più recente dalla pagina [GitHub Releases](https://github.com/muccio/BioResynth/releases):

### macOS (`BioResynth-macOS-Universal.zip` — Apple Silicon `arm64` + Intel `x86_64`)
- **VST3**: copia `BioResynth.vst3` in `/Library/Audio/Plug-Ins/VST3/` (oppure `~/Library/Audio/Plug-Ins/VST3/`)
- **Audio Unit (AU)**: copia `BioResynth.component` in `/Library/Audio/Plug-Ins/Components/` (oppure `~/Library/Audio/Plug-Ins/Components/`)
- **Standalone**: trascina `BioResynth.app` in `/Applications/`

> **Nota Gatekeeper macOS (build non notarizzate):** se macOS blocca l'apertura del plugin o dell'app, esegui nel Terminale:
> ```bash
> sudo xattr -cr /Library/Audio/Plug-Ins/VST3/BioResynth.vst3
> sudo xattr -cr /Library/Audio/Plug-Ins/Components/BioResynth.component
> xattr -cr /Applications/BioResynth.app
> ```

### Windows (`BioResynth-Windows-x64.zip` — Windows 10/11 64-bit)
- **VST3**: copia la cartella `BioResynth.vst3` in `C:\Program Files\Common Files\VST3\`
- **Standalone**: avvia direttamente `BioResynth.exe`

---

## 2. Riferimento Tonale C3 (1:1 con il Suono Originale)

Una volta completata l'analisi di un file o di una cattura di 3 secondi:

- **C3 (Nota MIDI 60)** è la **nota radice di riferimento (1:1)**: premendo **C3** (evidenziata in verde acqua con l'etichetta **`C3*`** sulla tastiera integrata) con le macro `Body Size` e `Temperature` al centro (`0.50`), BioResynth riproduce il timbro risintetizzato alla **esatta frequenza fondamentale ($f_0$) originale**, con la stessa velocità di pulsazione (`Pulse Hz`) e durata di frase del suono analizzato.
- **Trasposizione Cromatica Completa**: tutte le note sopra e sotto C3 traspongono cromaticamente l'intero modello bioacustico su tutta l'estensione MIDI (`0–127`), scalando in modo organico anche l'articolazione degli impulsi.
- **Polifonia a 8 Voci**: puoi suonare accordi completi, linee melodiche legate, usare la **Velocity MIDI**, il **Pitch Bend** (`±2` semitoni) e il **Pedale Sustain (`CC 64`)**.

---

## 3. Come Suonare BioResynth (4 Modi)

1. **Controller MIDI / Piano Roll della DAW**
   - In **DAW**: carica BioResynth su una traccia *Instrument / MIDI*, arma la traccia per la registrazione MIDI e suona dalla tua master keyboard o scrivi note nel Piano Roll (con **C3 = suono originale**).
   - In **Standalone**: tutte le tastiere MIDI USB/virtuali collegate vengono **abilitate automaticamente all'avvio** (e in hot-plug quando ne colleghi una nuova). Puoi comunque verificare uscite audio e porte MIDI dal pulsante **Options → Audio/MIDI Settings** in alto a sinistra.
2. **Tastiera del Computer (QWERTY)**
   - Clicca all'interno della finestra di BioResynth e usa i tasti del computer per suonare l'ottava cromatica a partire da **C3**:
     - Tasti bianchi (da C3 a C4): `A` (C3), `S` (D3), `D` (E3), `F` (F3), `G` (G3), `H` (A3), `J` (B3), `K` (C4)
     - Tasti neri: `W` (C#3), `E` (D#3), `T` (F#3), `Y` (G#3), `U` (A#3)
3. **Tastiera Virtuale Integrata (Mouse)**
   - Clicca o trascina col mouse sulla tastiera a 5 ottave (`C1–C6`) nella parte inferiore dell'interfaccia. Il tasto **`C3*`** indica il riferimento 1:1.
4. **Pulsante `Play C3` e Modalità `Auto-Trig`**
   - **`Play C3`**: riproduce istantaneamente una nota di test su **C3** per ascoltare subito il risultato dell'analisi.
   - **`Auto-Trig`**: se attivato, genera autonomamente richiami bioacustici su C3 in base alla densità rilevata e allo slider `Auto Chance` (utile per soundscape generativi). Di default è **disattivato** per permettere l'esecuzione manuale da tastiera.

Nella barra superiore, accanto a `Auto-Trig`, è presente un **indicatore luminoso di livello d'uscita (Output Meter)** che si illumina in verde acqua ogni volta che il motore audio genera suono.

---

## 4. Analisi Audio: Caricamento File e Cattura Live (3s)

### A. Caricare un File Audio (`Load File` o Drag & Drop)
- Premi **`Load File`** (oppure trascina un file `.wav`, `.aiff`, `.aif` o `.flac` direttamente sul pannello grafico centrale).
- Il motore rimuove automaticamente eventuali silenzi iniziali/finali, estrae i descrittori in background (senza mai interrompere l'audio) e aggiorna la barra di stato con `Ready (C3 = ... Hz)`.

### B. Catturare 3 Secondi di Audio Live (`Capture 3s`)
- **In Standalone (`BioResynth.app` / `BioResynth.exe`)**:
  1. Al primo avvio su macOS, consenti l'accesso al **Microfono** quando richiesto dal sistema.
  2. Verifica in **Options → Audio/MIDI Settings** che l'ingresso (*Input*) sia impostato sul microfono o sulla scheda audio desiderata (l'ingresso è già attivo di default e non viene mai inviato direttamente alle casse, evitando qualsiasi innesco/feedback).
  3. Premi **`Capture 3s`** ed emetti o riproduci il suono: al termine dei 3 secondi l'analisi parte automaticamente e lo strumento è subito suonabile su **C3**.

- **In DAW (VST3 / AU tramite Sidechain)**:
  Poiché BioResynth è uno **strumento virtuale (`Instrument / Synth`)**, nelle DAW l'ingresso audio per la cattura viene ricevuto tramite il bus **Sidechain**:
  - **Ableton Live**: carica BioResynth su una traccia MIDI; nell'intestazione del dispositivo VST3/AU apri il menu **Sidechain** e seleziona la traccia audio o l'ingresso microfono da catturare, poi premi `Capture 3s`.
  - **Logic Pro**: carica BioResynth (AU Instrument) su una traccia Software Instrument; in alto a destra nella finestra del plugin seleziona la sorgente nel menu **Side Chain**, poi premi `Capture 3s`.
  - **Reaper**: inserisci BioResynth su una traccia; invia un segnale audio ai canali 1/2 della traccia (o registra da input audio sulla stessa traccia) e premi `Capture 3s`.
  - **Cubase / Studio One / FL Studio**: attiva il pulsante **Side-Chain** nell'header del plugin VST3, instrada una mandata dalla traccia audio sorgente e premi `Capture 3s`.

> Se durante `Capture 3s` non arriva alcun segnale audio, BioResynth mostra l'avviso `No audio signal detected (check input/sidechain)` e **mantiene intatto il preset corrente** senza sovrascriverlo con il silenzio.

---

## 5. Riferimento dei Controlli

### Pannello Centrale (Visualizzatore Bioacustico)
- **Barra dei Descrittori**: mostra `Root C3` ($f_0$ estratta in Hz), `Pulse` (frequenza di modulazione impulsiva in Hz), `Sub-AM` (percentuale di sub-armoniche/rugosità) e `Slope` (inclinazione spettrale in dB/ottava).
- **Hilbert Pulse Envelope (Sinistra)**: visualizza la forma d'onda normalizzata del singolo impulso estratto nella fase iniziale (*Early*, verde acqua) e finale (*Late*, ambra).
- **Harmonic Spectrum H1–H16 (Destra)**: mostra l'ampiezza relativa delle prime 16 armoniche utilizzate per costruire la wavetable del nucleo tonale.

### 8 Macro Principali (Manopole Rotative)
| Controllo | Valore Neutro | Funzione |
| :--- | :---: | :--- |
| **Body Size** | `0.50` | Scala la dimensione corporea virtuale: valori più alti abbassano $f_0$, formanti e velocità degli impulsi allungando la frase; a `0.50` mantiene il rapporto 1:1 su C3. |
| **Temperature** | `0.50` | Controlla il metabolismo ritmico: accelera o rallenta `Pulse Hz` e la densità dei richiami (`0.50` = velocità originale 1:1). |
| **Chaos** | `0.25` | Aumenta la sub-modulazione AM a $0.5 \cdot f_0$, la saturazione non lineare del filtro SVF, il drift organico di fase e la comparsa di micro-gocce sonore (*droplets*). |
| **Pulse Width** | `0.50` | Effettua il morphing continuo della forma dell'impulso tra il profilo *Early/Narrow* (`0.0`) e quello *Late/Wide* (`1.0`). |
| **Noise Mix** | `0.20` | Dosaggio della componente di soffio/rumore filtrato attraverso i 3 filtri passa-banda risonanti accordati sulle **formanti** estratte. |
| **Chorus** | `0.35` | Densità dello sciame/coro: attiva 6 linee di ritardo parallele con offset sfalsati, micro-modulazione LFO e apertura stereo Haas. |
| **Distance** | `0.25` | Simula la distanza acustica nell'ambiente: applica assorbimento sulle alte frequenze (low-pass), restringe l'immagine stereo diretta e aumenta la mandata ambiente. |
| **Reverb** | `0.22` | Quantità di riverbero algoritmico (oppure convoluzione se è stata caricata una IR personalizzata). |

### Controlli Secondari
- **Auto Chance**: probabilità (`0..1`) che un evento venga innescato quando `Auto-Trig` è attivo.
- **Pulse FM**: profondità della micro-modulazione di frequenza (`pulseFreqTable`) accoppiata in fase a ogni singolo impulso.
- **Output (dB)**: guadagno d'uscita generale (`-24 dB .. +12 dB`) con soft-clipper finale di protezione.
- **Load IR**: carica una risposta all'impulso personalizzata (`.wav`, `.aiff`, `.flac`) nel motore a convoluzione stereo al posto del riverbero algoritmico.

---

## 6. Risoluzione dei Problemi (Troubleshooting)

- **Non sento alcun suono premendo i tasti:**
  1. Premi il pulsante **`Play C3`** in alto o clicca col mouse sui tasti della tastiera in basso: osserva se l'indicatore **Output Meter** (accanto ad `Auto-Trig`) si illumina in verde acqua.
  2. Se l'Output Meter si illumina ma non senti audio:
     - In **Standalone**, apri **Options → Audio/MIDI Settings**, verifica il dispositivo **Output** selezionato, i canali attivi e premi il pulsante **Test** per verificare l'uscita della scheda audio.
     - In **DAW**, controlla che la traccia non sia in Mute e che il routing d'uscita vada al Master.
  3. Se la tua tastiera MIDI esterna non fa illuminare i tasti in basso:
     - In **DAW**, assicurati che il pulsante **Record Arm / Monitor In** della traccia Instrument sia attivo.
     - In **Standalone**, apri **Options → Audio/MIDI Settings** e verifica che la casella accanto al tuo controller in *Active MIDI Inputs* sia spuntata.
- **`Capture 3s` mostra `No audio signal detected`:**
  - In **DAW**, collega una sorgente audio al menu **Sidechain** del plugin e assicurati che la sorgente stia effettivamente riproducendo audio durante i 3 secondi di cattura.
  - In **Standalone** su macOS, verifica in *Impostazioni di Sistema → Privacy e Sicurezza → Microfono* che `BioResynth` abbia il permesso attivo.
