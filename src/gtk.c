#include "ui.h"
#include <gtk/gtk.h>

static const unsigned char logo_svg[] = {
#include "logo.inc"
};

static const char *const SOUND_LABELS[] = {"Snap (Crisp)", "Thock (Warm)", "Pop (Soft)"};

static GtkWidget *window, *status_label, *toggle_switch, *autostart_switch, *sound_dropdown;
static bool updating;

GApplication *panel_application(void)
{
    return G_APPLICATION(gtk_application_new(APP_ID, G_APPLICATION_HANDLES_COMMAND_LINE));
}

void panel_refresh(AppState *st)
{
    if (!window)
        return;
    updating = true;
    gtk_switch_set_active(GTK_SWITCH(toggle_switch), st->daemon_pid > 0);
    gtk_switch_set_active(GTK_SWITCH(autostart_switch), st->autostart);
    gtk_combo_box_set_active(GTK_COMBO_BOX(sound_dropdown), st->sound_idx);
    const char *status = st->error == SAVE_ERROR ? "Could not save this setting" :
                         st->error == AUDIO_ERROR ? "Sound preview unavailable" :
                         st->failed ? "Check clipboard access" :
                         st->daemon_pid ? "Watching clipboard" : "Paused";
    gtk_label_set_text(GTK_LABEL(status_label), status);
    updating = false;
}

static gboolean on_toggle_changed(GtkSwitch *sw, gboolean active, gpointer data)
{
    (void)sw;
    if (!updating)
        return !set_watching(data, active);
    return FALSE;
}

static gboolean on_autostart_changed(GtkSwitch *sw, gboolean active, gpointer data)
{
    (void)sw;
    if (!updating) {
        AppState *st = data;
        set_autostart(st, active);
        return st->autostart != active;
    }
    return FALSE;
}

static void on_test_snap(GtkButton *btn, gpointer data)
{
    (void)btn;
    preview(data);
}

static void on_sound_changed(GtkComboBox *combo, gpointer data)
{
    if (!updating)
        select_sound(data, gtk_combo_box_get_active(combo));
}

static GtkWidget *make_row(const char *title, const char *subtitle, GtkWidget *control)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_top(row, 8);
    gtk_widget_set_margin_bottom(row, 8);
    gtk_widget_set_margin_start(row, 12);
    gtk_widget_set_margin_end(row, 12);

    GtkWidget *labels = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(labels, TRUE);

    GtkWidget *t = gtk_label_new(title);
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    char *markup = g_markup_printf_escaped("<b>%s</b>", title);
    gtk_label_set_markup(GTK_LABEL(t), markup);
    g_free(markup);
    gtk_label_set_mnemonic_widget(GTK_LABEL(t), control);
    atk_object_set_name(gtk_widget_get_accessible(control), title);

    GtkWidget *s = gtk_label_new(subtitle);
    gtk_widget_set_halign(s, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(s), GTK_STYLE_CLASS_DIM_LABEL);

    gtk_container_add(GTK_CONTAINER(labels), t);
    gtk_container_add(GTK_CONTAINER(labels), s);
    gtk_container_add(GTK_CONTAINER(row), labels);

    gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
    gtk_container_add(GTK_CONTAINER(row), control);
    return row;
}

void panel_present(AppState *st)
{
    if (window) {
        gtk_window_present(GTK_WINDOW(window));
        return;
    }

    GtkWidget *win = gtk_application_window_new(GTK_APPLICATION(st->app));
    window = win;
    gtk_window_set_title(GTK_WINDOW(win), "ProofClick");
    gtk_window_set_icon_name(GTK_WINDOW(win), "proofclick");
    gtk_window_set_default_size(GTK_WINDOW(win), 400, -1);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_top(root, 20);
    gtk_widget_set_margin_bottom(root, 20);
    gtk_widget_set_margin_start(root, 20);
    gtk_widget_set_margin_end(root, 20);

    // Header with embedded SVG logo
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_halign(header, GTK_ALIGN_CENTER);

    GBytes *svg_bytes = g_bytes_new_static(logo_svg, sizeof(logo_svg));
    GInputStream *stream = g_memory_input_stream_new_from_bytes(svg_bytes);
    // Rasterize at 3x (288px) so the logo stays sharp on HiDPI/fractional-scaled displays.
    GdkPixbuf *pix = gdk_pixbuf_new_from_stream_at_scale(stream, 288, 288, TRUE, NULL, NULL);
    g_object_unref(stream);
    g_bytes_unref(svg_bytes);

    if (pix) {
        cairo_surface_t *surface = gdk_cairo_surface_create_from_pixbuf(pix, 3, NULL);
        GtkWidget *img = gtk_image_new_from_surface(surface);
        gtk_container_add(GTK_CONTAINER(header), img);
        cairo_surface_destroy(surface);
        g_object_unref(pix);
    }

    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='x-large' weight='bold'>ProofClick</span>");
    gtk_container_add(GTK_CONTAINER(header), title);

    GtkWidget *sub = gtk_label_new("Hear when your clipboard text changes");
    gtk_style_context_add_class(gtk_widget_get_style_context(sub), GTK_STYLE_CLASS_DIM_LABEL);
    gtk_container_add(GTK_CONTAINER(header), sub);

    status_label = gtk_label_new(NULL);
    gtk_container_add(GTK_CONTAINER(header), status_label);
    gtk_container_add(GTK_CONTAINER(root), header);

    // Card frame with controls
    GtkWidget *card = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(card), GTK_SELECTION_NONE);

    toggle_switch = gtk_switch_new();
    g_signal_connect(toggle_switch, "state-set", G_CALLBACK(on_toggle_changed), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Clipboard Snap", "Click when clipboard text changes", toggle_switch));

    sound_dropdown = gtk_combo_box_text_new();
    for (guint i = 0; i < G_N_ELEMENTS(SOUND_LABELS); i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(sound_dropdown), SOUND_LABELS[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(sound_dropdown), st->sound_idx);
    g_signal_connect(sound_dropdown, "changed", G_CALLBACK(on_sound_changed), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Click Sound", "Choose a preset", sound_dropdown));

    GtkWidget *test_btn = gtk_button_new_with_label("Play");
    g_signal_connect(test_btn, "clicked", G_CALLBACK(on_test_snap), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Test Sound", "Check notification volume", test_btn));

    autostart_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(autostart_switch), st->autostart);
    g_signal_connect(autostart_switch, "state-set", G_CALLBACK(on_autostart_changed), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Start at Login", "Auto-start background watcher", autostart_switch));

    gtk_container_add(GTK_CONTAINER(root), card);

    GtkWidget *footer = gtk_label_new(
        "Close this window to leave the watcher running.");
    gtk_label_set_line_wrap(GTK_LABEL(footer), TRUE);
    gtk_label_set_justify(GTK_LABEL(footer), GTK_JUSTIFY_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(footer), GTK_STYLE_CLASS_DIM_LABEL);
    gtk_container_add(GTK_CONTAINER(root), footer);

    gtk_container_add(GTK_CONTAINER(win), root);

    st->open = true;
    set_watching(st, true);
    gtk_widget_show_all(win);
    gtk_window_present(GTK_WINDOW(win));
}
