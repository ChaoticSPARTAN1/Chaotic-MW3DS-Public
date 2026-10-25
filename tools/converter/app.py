"""Chaotic MW3DS Converter: native, local-only desktop front end."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import queue
import threading
import webbrowser
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from build_job import ROOT, TITLE, home_icon_ppm, redact, run_job, state_dir
from catalog_model import COMPATIBILITY, default_plugins, load_catalog, scan_sources, source_status, valid_link

BG, PANEL, INPUT = "#171411", "#241f19", "#30281f"
TEXT, GOLD, MUTED, RUST = "#f3e7ce", "#c7a16a", "#c9b899", "#784c36"


class Converter(tk.Tk):
    def __init__(self, preview=False, artwork=None):
        super().__init__()
        self.preview, self.busy = preview, False
        self.events = queue.Queue()
        self.title(TITLE + " — Prototype / WIP")
        self.configure(bg=BG)
        self.geometry(f"1060x{min(930, self.winfo_screenheight() - 100)}")
        self.minsize(1020, min(820, self.winfo_screenheight() - 100))
        self.option_add("*Font", ("Segoe UI", 10))
        self.option_add("*selectBackground", RUST)
        self.option_add("*selectForeground", TEXT)
        self.values = {name: tk.StringVar() for name in ("game", "mods", "cia", "output", "plugins", "artwork")}
        self.modular = tk.BooleanVar(value=True)
        self.use_defaults = tk.BooleanVar(value=True)
        self.catalog_rows = load_catalog()
        self.default_plugin_count = sum(row["default"] and row["kind"] == "plugin" for row in self.catalog_rows)
        lua_count = sum(row["default"] and row["kind"] == "lua" for row in self.catalog_rows)
        disabled_count = sum(not row["default"] for row in self.catalog_rows)
        self.mod_sources = {}
        self.mods_scanned = False
        self.catalog_window = None
        self.default_status = tk.StringVar(value=f"Default reference: {self.default_plugin_count} plugins, "
                                          f"{lua_count} partial Lua/native integrations, {disabled_count} disabled entries.")
        self.progress_text = tk.StringVar(value="Ready to choose your files")
        self.controls = []
        if not preview:
            try:
                saved = json.loads((state_dir() / "settings.json").read_text(encoding="utf-8"))
                for name, variable in self.values.items():
                    if isinstance(saved.get(name), str):
                        variable.set(saved[name])
            except (FileNotFoundError, ValueError, OSError):
                pass
        self.icon_source = self.values["cia"].get()
        if not self.icon_source:
            for path in (ROOT / "build/MW3DS-Latest-Guidebook.cia", ROOT / ".tools/converter-local/engine.cia"):
                if path.is_file():
                    self.icon_source = str(path)
                    if not preview:
                        self.values["cia"].set(str(path))
                    break
        if artwork:
            self.values["artwork"].set(str(artwork))
        else:
            for path in (ROOT / ".tools/converter-local/banner.png", ROOT / "assets/mw3ds-home-banner-256.png"):
                if path.is_file() and not self.values["artwork"].get():
                    self.values["artwork"].set(str(path))
        if preview:
            for key, value in {"game": "Choose your Morrowind GOTY installation…",
                               "mods": "Optional — your unpacked mods",
                               "cia": "MW3DS-Latest.cia  ·  your trusted main build",
                               "output": "Choose a new folder for your installation package…"}.items():
                self.values[key].set(value)
            self.progress_text.set("Design preview · conversion is disabled")
        self.make_ui()
        if not preview and not self.values["mods"].get():
            bundled = ROOT / "bundled-mods" / "Data Files"
            if bundled.is_dir():
                self.values["mods"].set(str(bundled))
                self.refresh_mods(apply_defaults=not bool(self.values["plugins"].get()))
        if not preview and self.values["mods"].get():
            self.refresh_mods()
        self.protocol("WM_DELETE_WINDOW", self.close)
        self.after(100, self.poll)

    def label(self, parent, text, *, font=None, color=TEXT, **kw):
        options = {"bg": parent.cget("bg"), "fg": color, "anchor": "w"}
        if font:
            options["font"] = font
        options.update(kw)
        return tk.Label(parent, text=text, **options)

    def button(self, parent, text, command, primary=False):
        button = tk.Button(parent, text=text, command=command, bg=GOLD if primary else INPUT,
                           fg=BG if primary else TEXT, activebackground="#d7b781",
                           activeforeground=BG, relief="flat", bd=0, padx=16, pady=6,
                           cursor="hand2", disabledforeground=BG if primary else TEXT,
                           font=("Segoe UI", 10, "bold") if primary else ("Segoe UI", 10))
        self.controls.append(button)
        return button

    def make_ui(self):
        # Keep the action/status area visible when the window is short or DPI is high.
        scroller = tk.Frame(self, bg=BG)
        scroller.pack(fill="both", expand=True)
        canvas = tk.Canvas(scroller, bg=BG, bd=0, highlightthickness=0, height=200)
        scrollbar = ttk.Scrollbar(scroller, orient="vertical", command=canvas.yview)
        scrollbar.pack(side="right", fill="y")
        canvas.pack(side="left", fill="both", expand=True)
        canvas.configure(yscrollcommand=scrollbar.set)
        content = tk.Frame(canvas, bg=BG)
        content_id = canvas.create_window((0, 0), window=content, anchor="nw")
        content.bind("<Configure>", lambda event: canvas.configure(scrollregion=canvas.bbox("all")))
        canvas.bind("<Configure>", lambda event: canvas.itemconfigure(content_id, width=event.width))
        self.bind("<MouseWheel>", lambda event: canvas.yview_scroll(-int(event.delta / 120), "units"))
        header = tk.Frame(content, bg=BG)
        header.pack(fill="x", padx=30, pady=(16, 12))
        self.label(header, "CHAOTIC   ·   PROTOTYPE / WORK IN PROGRESS", font=("Cambria", 11, "bold"), color=GOLD).pack(anchor="w")
        self.label(header, TITLE, font=("Cambria", 28), color=TEXT).pack(anchor="w", pady=(2, 5))
        self.label(header, "Bring your Morrowind GOTY world to your handheld.", color=MUTED).pack(anchor="w")
        self.label(header, "Successful conversion does not guarantee mod compatibility. Custom native ports are partial; "
                   "this GUI does not enable OpenMW Lua. Other installed mods are not automatically carried forward.",
                   wraplength=950, justify="left", color=TEXT).pack(anchor="w", pady=(10, 7))
        catalog_button = self.button(header, "Default mod catalog & compatibility limits", self.open_catalog)
        catalog_button.pack(anchor="w")
        self.controls.remove(catalog_button)  # Read-only information remains available in preview and during work.
        tk.Frame(content, bg=RUST, height=2).pack(fill="x", padx=30)

        body = tk.Frame(content, bg=BG)
        body.pack(fill="x", padx=30, pady=12)
        form = tk.Frame(body, bg=PANEL, padx=20, pady=12)
        form.pack(side="left", fill="both", expand=True)
        sidebar = tk.Frame(body, bg=BG, width=278)
        sidebar.pack(side="right", fill="y", padx=(22, 0))
        sidebar.pack_propagate(False)
        self.label(form, "01   YOUR FILES", font=("Segoe UI", 10, "bold"), color=GOLD).pack(anchor="w", pady=(0, 12))
        for name, title, hint in (
            ("game", "Morrowind GOTY", "The folder containing Morrowind.ini and Data Files."),
            ("mods", "Mods folder  ·  optional", "Leave blank for the original GOTY game."),
            ("cia", "Engine installer", "A trusted main-build CIA with your HOME icon, banner and audio."),
            ("output", "Installation package", "A new folder outside your source repositories."),
        ):
            self.label(form, title, font=("Segoe UI", 10, "bold")).pack(anchor="w")
            row = tk.Frame(form, bg=PANEL)
            row.pack(fill="x", pady=(3, 2))
            entry = tk.Entry(row, textvariable=self.values[name], bg=INPUT, fg=TEXT,
                             insertbackground=GOLD, relief="flat", bd=0, highlightthickness=1,
                             highlightbackground="#4d3e2f", highlightcolor=GOLD,
                             disabledbackground=INPUT, disabledforeground=MUTED)
            entry.pack(side="left", fill="x", expand=True, ipady=5)
            self.controls.append(entry)
            self.button(row, "Browse", lambda key=name: self.browse(key)).pack(side="right", padx=(7, 0))
            self.label(form, hint, color=MUTED, font=("Segoe UI", 9)).pack(anchor="w", pady=(0, 8))

        self.label(sidebar, "YOUR HOME BANNER", font=("Segoe UI", 10, "bold"), color=GOLD).pack(anchor="w")
        self.art_label = tk.Label(sidebar, bg=INPUT, fg=MUTED, text="Local artwork preview", height=8)
        self.art_label.pack(fill="x", pady=(8, 6))
        self.refresh_artwork()
        self.button(sidebar, "Choose preview image", self.choose_artwork).pack(anchor="w", pady=(0, 4))
        self.label(sidebar, "Local reference. Your CIA retains\nits own artwork and theme audio.",
                   color=MUTED, font=("Segoe UI", 9), justify="left").pack(anchor="w")
        icon_row = tk.Frame(sidebar, bg=BG)
        icon_row.pack(fill="x", pady=(12, 0))
        self.icon_label = tk.Label(icon_row, bg=INPUT, fg=TEXT, width=12, height=6, text="Select CIA\nfor icon")
        self.icon_label.pack(side="left", padx=(0, 12))
        icon_text = tk.Frame(icon_row, bg=BG)
        icon_text.pack(side="left", fill="both", expand=True)
        self.label(icon_text, "HOME ICON", color=GOLD, font=("Segoe UI", 10, "bold")).pack(anchor="w", pady=(10, 5))
        self.label(icon_text, "Actual CIA icon\n48 × 48 · enlarged", color=MUTED,
                   font=("Segoe UI", 9), justify="left").pack(anchor="w")
        self.refresh_icon()
        self.label(sidebar, "Includes Morrowind, Tribunal\nand Bloodmoon.", color=TEXT,
                   font=("Segoe UI", 10), justify="left").pack(anchor="w", pady=(10, 0))

        options = tk.Frame(content, bg=BG)
        options.pack(fill="x", padx=30)
        self.label(options, "02   MOD OPTIONS", font=("Segoe UI", 10, "bold"), color=GOLD).pack(anchor="w")
        row = tk.Frame(options, bg=BG)
        row.pack(fill="x", pady=8)
        self.label(row, "Plugin filenames in load order:").pack(side="left")
        entry = tk.Entry(row, textvariable=self.values["plugins"], bg=INPUT, fg=TEXT,
                         insertbackground=GOLD, relief="flat", disabledbackground=INPUT,
                         disabledforeground=MUTED)
        entry.pack(side="left", fill="x", expand=True, padx=10, ipady=7)
        self.controls.append(entry)
        self.label(options, "Separate .esp / .esm names with semicolons. Leave blank for GOTY only. Review the default catalog before changing mods.",
                   color=MUTED, font=("Segoe UI", 9)).pack(anchor="w")
        defaults = tk.Checkbutton(options, text="Select available default plugins when I choose a mods folder",
                                  variable=self.use_defaults, bg=BG, fg=TEXT, disabledforeground=TEXT,
                                  activebackground=BG, activeforeground=TEXT, selectcolor=INPUT,
                                  bd=0, highlightthickness=0)
        defaults.pack(anchor="w", pady=(8, 0))
        self.controls.append(defaults)
        self.button(options, "Use available defaults", lambda: self.refresh_mods(apply_defaults=True)).pack(anchor="w", pady=(5, 3))
        tk.Label(options, textvariable=self.default_status, bg=BG, fg=MUTED, anchor="w",
                 justify="left", wraplength=950, font=("Segoe UI", 9)).pack(anchor="w")
        check = tk.Checkbutton(options, text="Keep plugin choices available in the game’s Mods menu",
                               variable=self.modular, bg=BG, fg=TEXT, activebackground=BG,
                               activeforeground=TEXT, disabledforeground=TEXT,
                               selectcolor=INPUT, bd=0, highlightthickness=0)
        check.pack(anchor="w", pady=(7, 9))
        self.controls.append(check)

        footer = tk.Frame(self, bg=PANEL, padx=18, pady=12)
        footer.pack(fill="x", padx=30, pady=(5, 22))
        top = tk.Frame(footer, bg=PANEL)
        top.pack(fill="x")
        tk.Label(top, textvariable=self.progress_text, bg=PANEL, fg=GOLD,
                 font=("Segoe UI", 10, "bold")).pack(side="left")
        self.start_button = self.button(top, "Convert & create package", self.start, primary=True)
        self.start_button.pack(side="right")
        style = ttk.Style(self)
        style.theme_use("clam")
        style.configure("Chaotic.Horizontal.TProgressbar", background=GOLD, troughcolor=INPUT,
                        bordercolor=INPUT, lightcolor=GOLD, darkcolor=RUST)
        self.progress = ttk.Progressbar(footer, mode="indeterminate", style="Chaotic.Horizontal.TProgressbar")
        self.progress.pack(fill="x", pady=(10, 8))
        self.log_widget = tk.Text(footer, height=4, bg=BG, fg=MUTED, font=("Consolas", 9),
                                  bd=0, relief="flat", wrap="word", state="disabled")
        self.log_widget.pack(fill="both", expand=True)
        self.append("PROTOTYPE / WIP · Review mod compatibility before conversion. Settings and logs stay on this PC.")
        if self.preview:
            for control in self.controls:
                control.configure(state="disabled")

    def refresh_artwork(self):
        path = Path(self.values["artwork"].get())
        try:
            from PIL import Image, ImageTk
            with Image.open(path) as image:
                image.thumbnail((276, 138), Image.Resampling.LANCZOS)
                self.art = ImageTk.PhotoImage(image.convert("RGB"))
        except (ImportError, OSError, ValueError):
            try:
                self.art = tk.PhotoImage(file=str(path))
                factor = max(1, (self.art.width() + 275) // 276, (self.art.height() + 137) // 138)
                self.art = self.art.subsample(factor)
            except (tk.TclError, OSError):
                return
        self.art_label.configure(image=self.art, text="", height=138)

    def choose_artwork(self):
        chosen = filedialog.askopenfilename(title="Local HOME artwork reference", filetypes=[("Images", "*.png *.jpg *.jpeg")])
        if chosen:
            self.values["artwork"].set(chosen)
            self.refresh_artwork()

    def refresh_icon(self):
        try:
            self.home_icon = tk.PhotoImage(data=home_icon_ppm(Path(self.icon_source)), format="PPM").zoom(2)
        except (OSError, ValueError, tk.TclError):
            self.icon_label.configure(image="", width=12, height=6, text="Select CIA\nfor icon")
            return
        self.icon_label.configure(image=self.home_icon, text="", width=96, height=96)

    def refresh_mods(self, apply_defaults=False):
        value = self.values["mods"].get().strip()
        try:
            self.mod_sources = scan_sources(Path(value) if value else None)
            self.mods_scanned = bool(value)
        except (OSError, ValueError) as error:
            self.mod_sources = {}
            self.mods_scanned = False
            self.default_status.set("Mod folder could not be scanned. Choose an existing unpacked mods folder.")
            if apply_defaults:
                messagebox.showerror(TITLE, "Choose an existing unpacked mods folder before applying defaults.")
            return
        available = default_plugins(self.catalog_rows, self.mod_sources)
        missing = sum(row["default"] and row["kind"] == "plugin" and
                      not self.mod_sources.get(row["filename"].casefold()) for row in self.catalog_rows)
        self.default_status.set(f"{len(available)} of {self.default_plugin_count} default plugins available; {missing} not supplied. "
                                "Lua entries are reference only and are not enabled by this GUI.")
        if apply_defaults:
            if not self.mods_scanned:
                messagebox.showinfo(TITLE, "Choose your unpacked mods folder first. The catalog does not bundle mod files.")
                return
            self.values["plugins"].set("; ".join(available))
        if self.catalog_window is not None and self.catalog_window.winfo_exists():
            self.populate_catalog()

    def open_catalog(self):
        if self.catalog_window is not None and self.catalog_window.winfo_exists():
            self.catalog_window.lift()
            return
        window = self.catalog_window = tk.Toplevel(self)
        window.title("Chaotic MW3DS — Default mods & compatibility — Prototype / WIP")
        window.configure(bg=BG)
        window.geometry(f"1000x{min(830, self.winfo_screenheight() - 100)}")
        window.minsize(920, 680)
        window.transient(self)
        self.label(window, "DEFAULT MOD CATALOG   ·   PROTOTYPE / WIP", color=GOLD,
                   font=("Cambria", 17)).pack(anchor="w", padx=20, pady=(16, 6))
        self.label(window, "Reference lists the development profile. The permitted companion pack includes a subset. "
                   "“Found” confirms a source file exists, not that it is compatible.",
                   wraplength=940, justify="left").pack(anchor="w", padx=20, pady=(0, 10))
        style = ttk.Style(self)
        style.configure("Catalog.TNotebook", background=BG, borderwidth=0)
        style.configure("Catalog.TNotebook.Tab", background=INPUT, foreground=TEXT, padding=(14, 9))
        style.map("Catalog.TNotebook.Tab", background=[("selected", GOLD)], foreground=[("selected", BG)])
        tabs = ttk.Notebook(window, style="Catalog.TNotebook")
        tabs.pack(fill="both", expand=True, padx=20, pady=(0, 14))
        listing, limits = tk.Frame(tabs, bg=PANEL), tk.Frame(tabs, bg=PANEL)
        tabs.add(listing, text="Default mods & native ports")
        tabs.add(limits, text="Compatibility & limitations")
        table = tk.Frame(listing, bg=PANEL)
        table.pack(fill="both", expand=True, padx=10, pady=10)
        style.configure("Catalog.Treeview", background=INPUT, fieldbackground=INPUT, foreground=TEXT,
                        rowheight=28, font=("Segoe UI", 10))
        style.configure("Catalog.Treeview.Heading", background=PANEL, foreground=TEXT,
                        font=("Segoe UI", 10, "bold"))
        style.map("Catalog.Treeview", background=[("selected", GOLD)], foreground=[("selected", BG)])
        self.catalog_tree = ttk.Treeview(table, columns=("name", "transfer", "source", "default"),
                                        show="headings", height=12, style="Catalog.Treeview")
        for column, label, width in (("name", "Mod / feature", 280), ("transfer", "Transfer status", 290),
                                     ("source", "Local source", 210), ("default", "Reference", 90)):
            self.catalog_tree.heading(column, text=label)
            self.catalog_tree.column(column, width=width, minwidth=70)
        scroll = ttk.Scrollbar(table, orient="vertical", command=self.catalog_tree.yview)
        self.catalog_tree.configure(yscrollcommand=scroll.set)
        scroll.pack(side="right", fill="y")
        self.catalog_tree.pack(side="left", fill="both", expand=True)
        self.catalog_detail = tk.Text(listing, bg=BG, fg=TEXT, font=("Segoe UI", 10),
                                      height=7, wrap="word", relief="flat", padx=12, pady=10,
                                      state="disabled")
        self.catalog_detail.pack(fill="x", padx=10, pady=(0, 10))
        links = tk.Frame(listing, bg=PANEL)
        links.pack(fill="x", padx=10, pady=(0, 10))
        self.catalog_link_buttons = []
        for label, key in (("Mod page", "source_url"), ("Get files", "download_url"), ("Permissions", "permissions_url")):
            button = self.button(links, label, lambda field=key: self.open_mod_link(field))
            button.pack(side="left", padx=(0, 8))
            self.controls.remove(button)
            self.catalog_link_buttons.append((button, key))
        self.label(links, "Opens the author's site. Downloads may require sign-in.", color=MUTED,
                   font=("Segoe UI", 9)).pack(side="left", padx=8)
        self.catalog_tree.bind("<<TreeviewSelect>>", self.show_catalog_detail)
        text = tk.Text(limits, bg=PANEL, fg=TEXT, font=("Segoe UI", 11), wrap="word",
                       padx=18, pady=18, relief="flat")
        text_scroll = ttk.Scrollbar(limits, orient="vertical", command=text.yview)
        text.configure(yscrollcommand=text_scroll.set)
        text_scroll.pack(side="right", fill="y")
        text.pack(fill="both", expand=True)
        text.insert("1.0", COMPATIBILITY)
        text.configure(state="disabled")
        self.populate_catalog()

    def populate_catalog(self):
        self.catalog_tree.delete(*self.catalog_tree.get_children())
        self.displayed_mods = self.catalog_rows[:]
        known = {row["filename"].casefold() for row in self.catalog_rows}
        for name, sources in self.mod_sources.items():
            if name in known or name in {"morrowind.esm", "tribunal.esm", "bloodmoon.esm"}:
                continue
            self.displayed_mods.append(dict(name=sources[0].name, filename=sources[0].name,
                kind="lua" if name.endswith(".omwscripts") else "plugin", default=False,
                transfer="Unreviewed — compatibility unknown", coverage="No classification in the default catalog.",
                limits="Requires a separate dependency, scripting and gameplay review. Conversion success does not guarantee compatibility.",
                redistribution="Not bundled; source and permissions must be identified."))
        for i, row in enumerate(self.displayed_mods):
            self.catalog_tree.insert("", "end", iid=str(i), values=(row["name"], row["transfer"],
                source_status(row, self.mod_sources, self.mods_scanned), "Enabled" if row["default"] else "Not enabled"))
        if self.displayed_mods:
            self.catalog_tree.selection_set("0")
            self.show_catalog_detail()

    def show_catalog_detail(self, event=None):
        selection = self.catalog_tree.selection()
        if not selection:
            return
        row = self.displayed_mods[int(selection[0])]
        text = (f"{row['name']}  ·  {row['filename']}\n"
                f"Evidence: {row['coverage']}\nRemaining limits: {row['limits']}\n"
                f"Files: {row.get('redistribution', 'Not reviewed')}\n"
                "Reference = baseline profile status; it does not mean this GUI has selected or enabled the mod.")
        self.catalog_detail.configure(state="normal")
        self.catalog_detail.delete("1.0", "end")
        self.catalog_detail.insert("1.0", text)
        self.catalog_detail.configure(state="disabled")
        for button, key in self.catalog_link_buttons:
            button.configure(state="normal" if valid_link(row.get(key, "")) else "disabled")

    def open_mod_link(self, field):
        selection = self.catalog_tree.selection()
        if selection:
            url = self.displayed_mods[int(selection[0])].get(field, "")
            if valid_link(url):
                webbrowser.open_new_tab(url)

    def browse(self, key):
        if key == "cia":
            chosen = filedialog.askopenfilename(title="Select trusted main-build CIA", filetypes=[("CIA installer", "*.cia")])
        elif key == "output":
            parent = filedialog.askdirectory(title="Choose parent folder for a NEW installation package")
            chosen = str(Path(parent) / "Chaotic-MW3DS-Package") if parent else ""
        else:
            chosen = filedialog.askdirectory(title="Select GOTY installation" if key == "game" else "Select unpacked mods folder")
        if chosen:
            self.values[key].set(chosen)
            if key == "cia":
                self.icon_source = chosen
                self.refresh_icon()
            elif key == "mods":
                self.refresh_mods(apply_defaults=self.use_defaults.get())

    def append(self, text):
        self.log_widget.configure(state="normal")
        self.log_widget.insert("end", text + "\n")
        self.log_widget.see("end")
        self.log_widget.configure(state="disabled")

    def start(self):
        if self.busy or self.preview:
            return
        values = {key: variable.get().strip() for key, variable in self.values.items()}
        if any(not values[key] for key in ("game", "cia", "output")):
            messagebox.showerror(TITLE, "Choose your GOTY folder, main-build CIA and new output folder.")
            return
        try:
            local = state_dir()
            (local / "settings.json").write_text(json.dumps(values, indent=2), encoding="utf-8")
        except (ValueError, OSError):
            messagebox.showerror(TITLE, "Cannot access local application storage. No conversion started.")
            return
        self.busy = True
        for control in self.controls:
            control.configure(state="disabled")
        self.progress_text.set("Converting your GOTY installation…")
        self.progress.start(12)
        modular = self.modular.get()
        threading.Thread(target=self.worker, args=(values, modular), daemon=False).start()

    def worker(self, values, modular):
        replacements = {value: f"<{key.upper()}>" for key, value in values.items()
                        if key != "plugins" and value}
        replacements.update({str(Path.home()): "<HOME>", str(ROOT): "<PROJECT>"})
        def log(line):
            line = redact(line, replacements)
            self.events.put(("log", line))
            with (state_dir() / "converter.log").open("a", encoding="utf-8") as handle:
                handle.write(line + "\n")
        try:
            output = run_job(Path(values["game"]), Path(values["mods"]) if values["mods"] else None,
                             Path(values["cia"]), Path(values["output"]),
                             [item.strip() for item in values["plugins"].split(";") if item.strip()], modular, log)
            self.events.put(("done", str(output)))
        except (Exception, SystemExit) as error:
            self.events.put(("error", redact(str(error), replacements)))

    def poll(self):
        try:
            while True:
                kind, value = self.events.get_nowait()
                if kind == "log":
                    self.append(value)
                else:
                    self.busy = False
                    self.progress.stop()
                    for control in self.controls:
                        control.configure(state="normal")
                    self.progress_text.set("Installation package ready" if kind == "done" else "Conversion stopped")
                    if kind == "done":
                        self.append("Complete. The installation folder contains your CIA and converted game data.")
                        messagebox.showinfo(TITLE, "Package ready at:\n" + value + "\n\nYour SD card has not been modified.")
                    else:
                        self.append(value)
                        messagebox.showerror(TITLE, value)
        except queue.Empty:
            pass
        self.after(100, self.poll)

    def close(self):
        if self.busy:
            messagebox.showinfo(TITLE, "Conversion is still running. Keep this window open until it finishes.")
        else:
            self.destroy()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", action="store_true", help="Show a shareable preview with generic folder placeholders")
    parser.add_argument("--artwork", type=Path, help="Local reference image, never copied into source or settings in preview mode")
    args = parser.parse_args()
    Converter(args.preview, args.artwork).mainloop()
