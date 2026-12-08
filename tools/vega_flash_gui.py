#!/usr/bin/env python3
"""Desktop front end to vega_flash.py. All CAN operations stay in the CLI."""
from __future__ import annotations

import json
import os
from pathlib import Path
import queue
import re
import subprocess
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

ROOT = Path(__file__).resolve().parents[1]


def command_for(action, backend, channel, display, firmware, key):
    """Use argument lists, never a shell or a second protocol implementation."""
    if backend not in ('pcan', 'socketcan') or not channel.strip():
        raise ValueError('Válassz adaptert és adj meg csatornát.')
    node = int(display)
    if not 1 <= node <= 63:
        raise ValueError('A kijelzőazonosító 1 és 63 közötti szám legyen.')
    python = Path(sys.executable)
    if python.name.lower() == 'pythonw.exe':
        python = python.with_name('python.exe')
    cmd = [str(python), '-u', str(ROOT / 'tools/vega_flash.py'), '--backend', backend,
           '--channel', channel.strip(), '--bitrate', '250000', '--display', str(node)]
    if action == 'update':
        import vega_flash
        image_path, key_path = Path(firmware), Path(key)
        if not image_path.is_file() or not key_path.is_file():
            raise ValueError('Válaszd ki a firmware .bin fájlt és a készülék kulcsfájlját.')
        vega_flash.make_manifest(image_path.read_bytes(), vega_flash.load_key(key_path, node))
        cmd += ['--firmware', str(image_path), '--key', str(key_path)]
    elif action in ('scan', 'status', 'version', 'diagnose'):
        cmd.append('--' + action)
    else:
        raise ValueError('Ismeretlen művelet.')
    return cmd


class Flasher(ttk.Frame):
    def __init__(self, window):
        super().__init__(window, padding=18)
        self.window = window
        self.pack(fill='both', expand=True)
        window.title('Vega • CAN firmware feltöltő')
        window.geometry('980x740')
        window.minsize(820, 650)
        window.protocol('WM_DELETE_WINDOW', self.close)
        self.events = queue.Queue()
        self.process = None
        self.running = False
        self.cancelled = False
        self.closing = False
        self.action = None
        self.output = []
        self.controls = []
        self.backend = tk.StringVar(value='pcan')
        self.channel = tk.StringVar(value='PCAN_USBBUS1')
        self.display = tk.StringVar(value='1')
        self.firmware = tk.StringVar(value=str(ROOT / 'build-can/sharp_lcd.bin'))
        self.key = tk.StringVar(value=str(ROOT / 'provisioning/display-1/device.json'))
        self.status_text = tk.StringVar(value='Készen áll. Válassz műveletet.')
        self._layout()
        window.after(80, self.poll)

    def _layout(self):
        self.columnconfigure(0, weight=1)
        self.rowconfigure(5, weight=1)
        ttk.Label(self, text='VEGA / CAN FELTÖLTŐ', font=('Segoe UI', 19, 'bold')).grid(row=0, column=0, sticky='w')
        ttk.Label(self, text='PCAN-USB és SocketCAN  •  250 kbit/s  •  hitelesített alkalmazásfrissítés').grid(row=1, column=0, sticky='w', pady=(3, 14))

        settings = ttk.LabelFrame(self, text='Kapcsolat és fájlok', padding=12)
        settings.grid(row=2, column=0, sticky='ew')
        settings.columnconfigure(1, weight=1)
        ttk.Label(settings, text='Adapter').grid(row=0, column=0, sticky='w', padx=(0, 12))
        backend = ttk.Combobox(settings, textvariable=self.backend, values=['pcan', 'socketcan'], state='readonly', width=15)
        backend.grid(row=0, column=1, sticky='w')
        backend.bind('<<ComboboxSelected>>', self.backend_changed)
        self.controls.append((backend, 'readonly'))
        ttk.Label(settings, text='Csatorna').grid(row=0, column=2, padx=(14, 8))
        self.channels = ttk.Combobox(settings, textvariable=self.channel, values=['PCAN_USBBUS1'], width=19)
        self.channels.grid(row=0, column=3, sticky='ew')
        self.controls.append((self.channels, 'normal'))
        ttk.Label(settings, text='Kijelző ID').grid(row=0, column=4, padx=(14, 8))
        node = ttk.Spinbox(settings, from_=1, to=63, textvariable=self.display, width=5)
        node.grid(row=0, column=5)
        self.controls.append((node, 'normal'))
        self.file_row(settings, 1, 'Firmware (.bin)', self.firmware, [('STM32 firmware', '*.bin')])
        self.file_row(settings, 2, 'Kulcsfájl (.json)', self.key, [('Készülékkulcs', '*.json')])

        actions = ttk.Frame(self)
        actions.grid(row=3, column=0, sticky='ew', pady=12)
        for col, (title, action) in enumerate([('Adapterkeresés', 'diagnose'), ('Kijelzőkeresés', 'scan'), ('Állapot', 'status'), ('Verzió', 'version'), ('Feltöltés', 'update')]):
            button = ttk.Button(actions, text=title, command=lambda a=action: self.start(a))
            button.grid(row=0, column=col, padx=(0, 7))
            self.controls.append((button, 'normal'))
        self.cancel_button = ttk.Button(actions, text='Megszakítás', command=self.cancel, state='disabled')
        self.cancel_button.grid(row=0, column=5)

        self.devices = ttk.Treeview(self, columns=('id', 'mode', 'version', 'valid'), show='headings', height=3)
        for name, title, width in [('id', 'Kijelző ID', 100), ('mode', 'Üzemmód', 170), ('version', 'Verzió', 160), ('valid', 'Alkalmazás', 150)]:
            self.devices.heading(name, text=title)
            self.devices.column(name, width=width)
        self.devices.grid(row=4, column=0, sticky='ew', pady=(0, 12))
        self.devices.bind('<<TreeviewSelect>>', self.select_device)

        log_frame = ttk.LabelFrame(self, text='Műveleti napló', padding=8)
        log_frame.grid(row=5, column=0, sticky='nsew')
        log_frame.columnconfigure(0, weight=1)
        log_frame.rowconfigure(0, weight=1)
        self.log = tk.Text(log_frame, height=10, wrap='word', state='disabled', font=('Consolas', 10))
        self.log.grid(row=0, column=0, sticky='nsew')
        scroll = ttk.Scrollbar(log_frame, orient='vertical', command=self.log.yview)
        scroll.grid(row=0, column=1, sticky='ns')
        self.log.configure(yscrollcommand=scroll.set)
        self.progress = ttk.Progressbar(self, mode='determinate', maximum=100)
        self.progress.grid(row=6, column=0, sticky='ew', pady=(12, 6))
        ttk.Label(self, textvariable=self.status_text, wraplength=900).grid(row=7, column=0, sticky='w')
        footer = ttk.Frame(self)
        footer.grid(row=8, column=0, sticky='ew', pady=(10, 0))
        ttk.Button(footer, text='Napló mentése', command=self.save_log).pack(side='left')
        ttk.Label(footer, text='Az első ST-Linkes bootloader-telepítés külön lépés.', foreground='#555555').pack(side='right')

    def file_row(self, parent, row, title, variable, types):
        ttk.Label(parent, text=title).grid(row=row, column=0, sticky='w', pady=(10, 0))
        entry = ttk.Entry(parent, textvariable=variable)
        entry.grid(row=row, column=1, columnspan=4, sticky='ew', pady=(10, 0))
        button = ttk.Button(parent, text='Tallózás…', command=lambda: self.browse(variable, types))
        button.grid(row=row, column=5, padx=(8, 0), pady=(10, 0))
        self.controls.extend([(entry, 'normal'), (button, 'normal')])

    def browse(self, variable, types):
        path = filedialog.askopenfilename(parent=self.window, filetypes=types + [('Minden fájl', '*.*')])
        if path:
            variable.set(path)

    def backend_changed(self, _event=None):
        self.channel.set('PCAN_USBBUS1' if self.backend.get() == 'pcan' else 'can0')

    def select_device(self, _event=None):
        selected = self.devices.selection()
        if selected and not self.running:
            self.display.set(self.devices.item(selected[0], 'values')[0])

    def append(self, text):
        self.log.configure(state='normal')
        self.log.insert('end', text + '\n')
        self.log.see('end')
        self.log.configure(state='disabled')

    def start(self, action):
        if self.running:
            return
        if action == 'diagnose' and self.backend.get() != 'pcan':
            messagebox.showinfo('SocketCAN', 'A Linux CAN-interfészét külön kell konfigurálni. Kijelzőkereséshez válaszd a Kijelzőkeresés gombot.', parent=self.window)
            return
        try:
            cmd = command_for(action, self.backend.get(), self.channel.get(), self.display.get(), self.firmware.get(), self.key.get())
        except Exception as exc:
            self.status_text.set('Nem indult el a művelet: ' + str(exc))
            self.append(str(exc))
            return
        self.running, self.cancelled, self.action = True, False, action
        self.output = []
        if action == 'scan':
            for item in self.devices.get_children():
                self.devices.delete(item)
        for control, _state in self.controls:
            control.configure(state='disabled')
        self.cancel_button.configure(state='normal')
        self.progress.configure(mode='indeterminate', value=0)
        self.progress.start(12)
        self.status_text.set('Művelet folyamatban…')
        self.append('\n—— ' + {'update': 'Firmware feltöltése', 'scan': 'Kijelzőkeresés', 'status': 'Állapotlekérdezés', 'version': 'Verziólekérdezés', 'diagnose': 'PCAN adapterkeresés'}[action] + ' ——')
        threading.Thread(target=self.worker, args=(cmd,), daemon=True).start()

    def worker(self, cmd):
        env = os.environ.copy()
        env['PYTHONIOENCODING'] = 'utf-8'
        try:
            proc = subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    text=True, encoding='utf-8', errors='replace', env=env,
                                    creationflags=subprocess.CREATE_NO_WINDOW if os.name == 'nt' else 0)
            self.events.put(('process', proc))
            for line in proc.stdout:
                self.events.put(('line', line.rstrip()))
            proc.stdout.close()
            self.events.put(('done', proc.wait()))
        except Exception as exc:
            self.events.put(('line', 'Indítási hiba: ' + str(exc)))
            self.events.put(('done', 3))

    def poll(self):
        try:
            while True:
                event, value = self.events.get_nowait()
                if event == 'process':
                    self.process = value
                    if self.cancelled:
                        self._terminate()
                elif event == 'line':
                    self.output.append(value)
                    self.append(value)
                    self.parse_line(value)
                elif event == 'done':
                    self.finish(value)
        except queue.Empty:
            pass
        if not (self.closing and not self.running):
            self.window.after(80, self.poll)

    def parse_line(self, line):
        stages = {'Verifying image...': (95, 'A flashkép CRC- és HMAC-ellenőrzése…'),
                  'Committing image...': (96, 'Az ellenőrzött alkalmazás érvényesítése…'),
                  'Rebooting device...': (98, 'A kijelző újraindítása és verzióellenőrzés…'),
                  'Waiting for application health...': (99, 'Az alkalmazás működésének visszaellenőrzése…')}
        if line in stages:
            value, text = stages[line]
            self.progress.stop()
            self.progress.configure(mode='determinate', value=value)
            self.status_text.set(text)
        progress = re.fullmatch(r'Write (\d+)/(\d+) bytes', line)
        if progress:
            sent, total = map(int, progress.groups())
            self.progress.stop()
            self.progress.configure(mode='determinate', value=min(94, sent * 94 / max(1, total)))
            self.status_text.set(f'Adatküldés: {sent:,} / {total:,} bájt. Utána ellenőrzés és újraindítás következik.')
        if line.startswith('{'):
            try:
                status = json.loads(line)
                if 'display' in status and 'mode' in status:
                    node = str(status['display'])
                    if self.devices.exists(node):
                        self.devices.delete(node)
                    self.devices.insert('', 'end', iid=node, values=(node, status['mode'], status['version'], 'Érvényes' if status['app_valid'] else 'Érvénytelen'))
            except (ValueError, KeyError):
                pass

    def finish(self, code):
        self.progress.stop()
        self.progress.configure(mode='determinate')
        self.process = None
        self.running = False
        for control, state in self.controls:
            control.configure(state=state)
        self.cancel_button.configure(state='disabled')
        verified = any(line.startswith('CAN UPDATE VERIFIED:') for line in self.output)
        if self.cancelled:
            self.progress['value'] = 0
            text = 'Megszakítva.'
            if self.action == 'update':
                text += ' Ha a törlés elkezdődött, a készülék helyreállítási módban maradhat; indíts teljes feltöltést újra.'
        elif code == 0 and (self.action != 'update' or verified):
            self.progress['value'] = 100
            text = 'Feltöltés és CAN-es visszaellenőrzés sikeres.' if self.action == 'update' else 'A művelet sikeresen befejeződött.'
            if self.action == 'diagnose':
                # The CLI emits pretty JSON after any driver warning lines.
                raw = '\n'.join(self.output)
                for pos, char in enumerate(raw):
                    if char == '[':
                        try:
                            adapters, _end = json.JSONDecoder().raw_decode(raw[pos:])
                            channels = [a['channel'] for a in adapters if isinstance(a, dict) and 'channel' in a]
                            if channels:
                                self.channels['values'] = channels
                                self.channel.set(channels[0])
                            break
                        except (ValueError, TypeError):
                            continue
        else:
            self.progress['value'] = 0
            text = f'A művelet sikertelen (hibakód: {code}). Részletek a naplóban.'
            if self.action == 'update' and code == 0 and not verified:
                text = 'A feltöltő nem igazolta a frissítés sikerét. Ellenőrizd a naplót.'
            if self.action == 'diagnose' and '[]' in self.output:
                text = 'Nem található PCAN adapter. Ellenőrizd a PEAK drivert és az USB-csatlakozást.'
            if any('driver is not loaded' in line for line in self.output):
                text = 'A PCAN illesztőprogram nem érhető el. Ellenőrizd a PEAK driver telepítését és az USB-csatlakozást.'
        self.status_text.set(text)
        self.append(text)
        if self.closing:
            self.window.destroy()

    def _terminate(self):
        if self.process is not None and self.process.poll() is None:
            try:
                self.process.terminate()
            except OSError:
                pass

    def cancel(self):
        if self.running:
            self.cancelled = True
            self.status_text.set('Megszakítás folyamatban…')
            self.cancel_button.configure(state='disabled')
            self._terminate()

    def close(self):
        if self.running:
            if not messagebox.askyesno('Folyamatban lévő művelet', 'Megszakítod a műveletet és bezárod az ablakot? Félbeszakított feltöltés után új teljes feltöltésre lehet szükség.', parent=self.window):
                return
            self.closing = True
            self.cancel()
        else:
            self.window.destroy()

    def save_log(self):
        path = filedialog.asksaveasfilename(parent=self.window, defaultextension='.log', initialfile='vega-flash.log', filetypes=[('Napló', '*.log')])
        if path:
            try:
                Path(path).write_text(self.log.get('1.0', 'end-1c'), encoding='utf-8')
            except OSError as exc:
                messagebox.showerror('Napló mentése', str(exc), parent=self.window)


def main():
    root = tk.Tk()
    style = ttk.Style(root)
    if 'vista' in style.theme_names():
        style.theme_use('vista')
    Flasher(root)
    root.mainloop()


if __name__ == '__main__':
    main()
