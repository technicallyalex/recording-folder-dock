# Custom Qt Widgets implementation

Approved: preserve functionality and native folder dialogs; own the plugin's appearance. Match the approved charcoal panels, modest rounding, cobalt accents, inline switches, compact footer and structured About panel.

- Add shared light/dark tokens and plugin-scoped styles. Follow OBS by default; expose Follow OBS / Dark / Light in About and persist the choice. Never set the application-wide stylesheet or palette.
- Custom-paint the two checkable button controls as icon/label/switch rows, retaining existing QPushButton signals, keyboard handling and checked state. Use wrapped labels at narrow widths.
- Apply one consistent style to dock, menus, preset manager, picker and About. Remove conflicting local overrides. Keep the logo 28px, unoutlined, on a contrasting button surface.
- Verify existing regression suite plus theme/switch rendering and appearance persistence; capture dark/light, narrow and high-DPI states. Preserve candidate builds and install only if OBS is closed.

No updater behavior change or publication is included.
