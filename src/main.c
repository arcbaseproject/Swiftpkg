#include <gtk/gtk.h>
#include <vte/vte.h>
#include <string.h>
#include "catalog.h"

typedef struct {
    GtkWindow *window;
    GtkStringList *rows;
    GtkSingleSelection *selection;
    GtkCustomFilter *filter;
    GtkWidget *search, *scope, *status, *refresh, *install, *remove, *update;
    GtkWidget *title, *details, *icon;
    gboolean busy;
} App;

static char *run_query(const char *flag, GError **error) {
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_setenv(launcher, "LC_ALL", "C", TRUE);
    GSubprocess *p = g_subprocess_launcher_spawn(launcher,error,"pacman",flag,"--color","never",NULL);
    g_object_unref(launcher);
    if (!p) return NULL;
    char *out = NULL, *err = NULL;
    gboolean ok = g_subprocess_communicate_utf8(p,NULL,NULL,&out,&err,error);
    if (ok && !g_subprocess_get_successful(p)) {
        g_set_error(error,G_IO_ERROR,G_IO_ERROR_FAILED,"%s",err && *err ? err : "pacman query failed");
        ok = FALSE;
    }
    g_object_unref(p); g_free(err);
    if (!ok) { g_free(out); return NULL; }
    return out;
}

static void load_worker(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
    (void)source; (void)data; (void)cancel;
    GError *error = NULL;
    char *local = run_query("-Q",&error);
    if (!local) { g_task_return_error(task,error); return; }
    char *sync = run_query("-Sl",&error);
    if (!sync) { g_free(local); g_task_return_error(task,error); return; }
    GHashTable *installed = g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
    GHashTable *seen = g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
    GPtrArray *result = g_ptr_array_new_with_free_func(g_free);
    PackageRow row;
    char **lines = g_strsplit(local,"\n",-1);
    for (guint i=0;lines[i];i++)
        if (parse_local(lines[i],&row)) g_hash_table_replace(installed,g_strdup(row.name),g_strdup(row.version));
    g_strfreev(lines); g_free(local);
    lines = g_strsplit(sync,"\n",-1);
    for (guint i=0;lines[i];i++) {
        if (!parse_sync(lines[i],&row)) continue;
        const char *v = g_hash_table_lookup(installed,row.name);
        g_ptr_array_add(result,g_strdup_printf("%s\t%s\t%s\t%s",row.repo,row.name,row.version,v?v:""));
        g_hash_table_add(seen,g_strdup(row.name));
    }
    g_strfreev(lines); g_free(sync);
    GHashTableIter it; gpointer key,value;
    g_hash_table_iter_init(&it,installed);
    while (g_hash_table_iter_next(&it,&key,&value))
        if (!g_hash_table_contains(seen,key))
            g_ptr_array_add(result,g_strdup_printf("local\t%s\t%s\t%s",(char*)key,(char*)value,(char*)value));
    g_hash_table_unref(seen); g_hash_table_unref(installed);
    g_task_return_pointer(task,result,(GDestroyNotify)g_ptr_array_unref);
}

static gboolean matches(gpointer item,gpointer user_data) {
    App *a = user_data;
    char **fields = g_strsplit(gtk_string_object_get_string(GTK_STRING_OBJECT(item)),"\t",4);
    const char *query = gtk_editable_get_text(GTK_EDITABLE(a->search));
    gboolean installed = fields[3] && *fields[3];
    guint scope = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->scope));
    gboolean result = (scope==0 || (scope==1 && installed) || (scope==2 && !installed))
        && (!*query || g_str_match_string(query,fields[1],TRUE) || g_str_match_string(query,fields[0],TRUE));
    g_strfreev(fields);
    return result;
}

static void update_count(GListModel *model,guint pos,guint removed,guint added,gpointer user_data) {
    (void)pos; (void)removed; (void)added;
    App *a=user_data;
    char *label=g_strdup_printf("Search %u packages",g_list_model_get_n_items(model));
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(a->search),label); g_free(label);
}
static void filter_changed(GtkWidget *widget,gpointer data) {
    (void)widget;
    App *a=data; gtk_filter_changed(GTK_FILTER(a->filter),GTK_FILTER_CHANGE_DIFFERENT);
}
static void scope_changed(GObject *obj,GParamSpec *spec,gpointer data) {
    (void)obj; (void)spec; filter_changed(NULL,data);
}
/* shortcut: matches icons by exact package name only (firefox-pure gets the fallback); map names via .desktop files if that is too sparse. */
static const char *package_icon(GtkWidget *widget,const char *name) {
    GtkIconTheme *theme=gtk_icon_theme_get_for_display(gtk_widget_get_display(widget));
    return name && gtk_icon_theme_has_icon(theme,name) ? name : "package-x-generic";
}
static char **selected(App *a) {
    GtkStringObject *item=gtk_single_selection_get_selected_item(a->selection);
    return item ? g_strsplit(gtk_string_object_get_string(item),"\t",4) : NULL;
}
static void selection_changed(GObject *obj,GParamSpec *spec,gpointer data) {
    (void)obj; (void)spec;
    App *a=data; char **f=selected(a);
    gboolean local=f && !strcmp(f[0],"local"), installed=f && *f[3];
    gtk_widget_set_sensitive(a->install,!a->busy && f && !local);
    gtk_widget_set_sensitive(a->remove,!a->busy && installed);
    gtk_widget_set_sensitive(a->update,!a->busy);
    gtk_button_set_label(GTK_BUTTON(a->install),installed?"Reinstall":"Install");
    gtk_label_set_text(GTK_LABEL(a->title),f?f[1]:"Select a package");
    gtk_image_set_from_icon_name(GTK_IMAGE(a->icon),package_icon(a->icon,f?f[1]:NULL));
    char *detail=f?g_strdup_printf("Repository: %s\nAvailable version: %s\nInstalled version: %s",f[0],local?"Not in sync repositories":f[2],installed?f[3]:"Not installed"):g_strdup("Browse the configured repositories or search by package name.");
    gtk_label_set_text(GTK_LABEL(a->details),detail); g_free(detail); g_strfreev(f);
}

static void loaded(GObject *src,GAsyncResult *res,gpointer data) {
    (void)src;
    App *a=data; GError *error=NULL;
    GPtrArray *array=g_task_propagate_pointer(G_TASK(res),&error);
    if (array) {
        g_ptr_array_add(array,NULL);
        gtk_string_list_splice(a->rows,0,g_list_model_get_n_items(G_LIST_MODEL(a->rows)),(const char * const *)array->pdata);
        g_ptr_array_unref(array);
        gtk_widget_set_visible(a->status,FALSE);
    } else {
        gtk_label_set_text(GTK_LABEL(a->status),error->message);
        g_error_free(error);
    }
    a->busy=FALSE; gtk_widget_set_sensitive(a->refresh,TRUE); selection_changed(NULL,NULL,a);
}
static void reload(GtkButton *button,gpointer data) {
    (void)button;
    App *a=data; if (a->busy) return;
    a->busy=TRUE; gtk_widget_set_sensitive(a->refresh,FALSE); selection_changed(NULL,NULL,a);
    gtk_label_set_text(GTK_LABEL(a->status),"Reading package databases…"); gtk_widget_set_visible(a->status,TRUE);
    GTask *t=g_task_new(NULL,NULL,loaded,a); g_task_run_in_thread(t,load_worker); g_object_unref(t);
}
static void setup(GtkSignalListItemFactory *factory,GtkListItem *item,gpointer data) {
    (void)factory; (void)data;
    GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12), *icon=gtk_image_new(), *text=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_image_set_pixel_size(GTK_IMAGE(icon),32);
    gtk_box_append(GTK_BOX(row),icon); gtk_box_append(GTK_BOX(row),text);
    gtk_widget_set_margin_top(row,6); gtk_widget_set_margin_bottom(row,6);
    gtk_widget_set_margin_start(row,12); gtk_widget_set_margin_end(row,12);
    GtkWidget *name=gtk_label_new(NULL), *meta=gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(name),0); gtk_label_set_xalign(GTK_LABEL(meta),0);
    gtk_label_set_ellipsize(GTK_LABEL(name),PANGO_ELLIPSIZE_END);
    gtk_label_set_ellipsize(GTK_LABEL(meta),PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(name,"heading"); gtk_widget_add_css_class(meta,"dim-label");
    gtk_box_append(GTK_BOX(text),name); gtk_box_append(GTK_BOX(text),meta);
    gtk_list_item_set_child(item,row);
}
static void bind_row(GtkSignalListItemFactory *factory,GtkListItem *item,gpointer data) {
    (void)factory; (void)data;
    GtkWidget *icon=gtk_widget_get_first_child(gtk_list_item_get_child(item));
    GtkWidget *name=gtk_widget_get_first_child(gtk_widget_get_next_sibling(icon));
    GtkStringObject *str=gtk_list_item_get_item(item);
    char **f=g_strsplit(gtk_string_object_get_string(str),"\t",4);
    gtk_label_set_text(GTK_LABEL(name),f[1]);
    gtk_image_set_from_icon_name(GTK_IMAGE(icon),package_icon(icon,f[1]));
    char *meta=g_strdup_printf("%s%s",f[2],*f[3]?"  ·  Installed":"");
    gtk_label_set_text(GTK_LABEL(gtk_widget_get_next_sibling(name)),meta);
    g_free(meta); g_strfreev(f);
}

/* Transactions run sudo pacman in a terminal as the regular user. sudo and pacman
   handle authentication, dependencies, signatures and confirmations. */
static gboolean transaction_close(GtkWindow *window,
                                  gpointer data)
{
    if (!g_object_get_data(G_OBJECT(window), "running"))
        return FALSE;
    /* Send Ctrl-C as if the user typed it so pacman cancels cleanly; close once it exits. */
    g_object_set_data(G_OBJECT(window), "close-pending", GINT_TO_POINTER(1));
    vte_terminal_feed_child(VTE_TERMINAL(data), "\x03", 1);
    return TRUE;
}

static void transaction_exited(VteTerminal *terminal,
                               gint status,
                               gpointer data)
{
    (void)terminal;

    GtkWindow *window = GTK_WINDOW(data);

    g_object_set_data(G_OBJECT(window), "running", NULL);
    reload(NULL, g_object_get_data(G_OBJECT(window), "app"));

    if (g_object_get_data(G_OBJECT(window), "close-pending")) {
        gtk_window_destroy(window);
        return;
    }

    gtk_window_set_title(window,
        status == 0
            ? "Transaction completed"
            : "Transaction failed or cancelled"
    );
}

/* VTE ignores the GTK theme; draw on the window background with the theme's text color. */
static void terminal_realize(GtkWidget *terminal, gpointer data)
{
    (void)data;
    GdkRGBA fg;
    gtk_widget_get_color(terminal, &fg);
    vte_terminal_set_colors(VTE_TERMINAL(terminal), &fg, NULL, NULL, 0);
}

static void transaction_spawned(VteTerminal *terminal,
                                GPid pid,
                                GError *error,
                                gpointer data)
{
    (void)pid;

    if (error) {
        vte_terminal_feed(terminal, error->message, -1);

        GtkWindow *window = GTK_WINDOW(data);
        g_object_set_data(G_OBJECT(window), "running", NULL);
        gtk_window_set_title(window, "Unable to start transaction");
    }
}

static void transaction(GtkButton *button, gpointer data)
{
    App *a = data;

    char **f = selected(a);
    char *target = NULL;
    const char *flag;

    if (button == GTK_BUTTON(a->update)) {
        flag = "-Syu";
    } else {
        if (!f)
            return;

        if (button == GTK_BUTTON(a->remove)) {
            flag = "-R";
            target = g_strdup(f[1]);
        } else {
            flag = "-S";
            target = g_strdup_printf("%s/%s", f[0], f[1]);
        }
    }

    GtkWindow *window = GTK_WINDOW(gtk_window_new());

    gtk_window_set_title(window, "Running pacman");
    gtk_window_set_default_size(window, 800, 450);
    gtk_window_set_transient_for(window, a->window);
    gtk_window_set_modal(window, TRUE);

    gtk_window_set_titlebar(window, gtk_header_bar_new());

    GtkWidget *terminal = vte_terminal_new();
    vte_terminal_set_clear_background(VTE_TERMINAL(terminal), FALSE);
    vte_terminal_set_scrollback_lines(VTE_TERMINAL(terminal), 10000);
    gtk_widget_set_margin_top(terminal, 12);
    gtk_widget_set_margin_bottom(terminal, 12);
    gtk_widget_set_margin_start(terminal, 16);
    gtk_widget_set_margin_end(terminal, 16);
    g_signal_connect(terminal, "realize", G_CALLBACK(terminal_realize), NULL);

    gtk_window_set_child(window, terminal);

    g_object_set_data(G_OBJECT(window), "running",
                      GINT_TO_POINTER(1));
    g_object_set_data(G_OBJECT(window), "app", a);

    g_signal_connect(window, "close-request",
                     G_CALLBACK(transaction_close), terminal);

    g_signal_connect(terminal, "child-exited",
                     G_CALLBACK(transaction_exited), window);

    char *argv[] = {
        "sudo",
        "pacman",
        (char *)flag,
        target ? "--" : NULL,
        target,
        NULL
    };

    vte_terminal_spawn_async(
        VTE_TERMINAL(terminal),
        VTE_PTY_DEFAULT,
        NULL,
        argv,
        NULL,
        G_SPAWN_SEARCH_PATH,
        NULL,
        NULL,
        NULL,
        -1,
        NULL,
        transaction_spawned,
        window
    );

    gtk_window_present(window);
    gtk_widget_grab_focus(terminal);

    g_free(target);
    g_strfreev(f);
}

static void activate(GtkApplication *app,gpointer data) {
    App *a=data;
    if (a->window) { gtk_window_present(a->window); return; }
    a->window=GTK_WINDOW(gtk_application_window_new(app));
    gtk_window_set_title(a->window,"SwiftPkg"); gtk_window_set_default_size(a->window,960,650);
    GtkWidget *root=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);
    gtk_widget_set_margin_top(root,16); gtk_widget_set_margin_bottom(root,16);
    gtk_widget_set_margin_start(root,16); gtk_widget_set_margin_end(root,16);
    gtk_window_set_child(a->window,root);
    GtkWidget *toolbar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
    a->search=gtk_search_entry_new(); gtk_widget_set_hexpand(a->search,TRUE);
    const char *scopes[]={"All packages","Installed","Not installed",NULL};
    a->scope=gtk_drop_down_new_from_strings(scopes);
    a->refresh=gtk_button_new_from_icon_name("view-refresh-symbolic");
    gtk_widget_set_tooltip_text(a->refresh,"Reload package list");
    gtk_accessible_update_property(GTK_ACCESSIBLE(a->refresh),GTK_ACCESSIBLE_PROPERTY_LABEL,"Reload package list",-1);
    a->update=gtk_button_new_with_label("Update system");
    gtk_widget_add_css_class(a->update,"suggested-action");
    gtk_box_append(GTK_BOX(toolbar),a->search); gtk_box_append(GTK_BOX(toolbar),a->scope);
    gtk_box_append(GTK_BOX(toolbar),a->refresh); gtk_box_append(GTK_BOX(toolbar),a->update);
    gtk_box_append(GTK_BOX(root),toolbar);
    a->rows=gtk_string_list_new(NULL);
    a->filter=gtk_custom_filter_new(matches,a,NULL);
    GtkFilterListModel *filtered=gtk_filter_list_model_new(G_LIST_MODEL(g_object_ref(a->rows)),GTK_FILTER(g_object_ref(a->filter)));
    gtk_filter_list_model_set_incremental(filtered,TRUE);
    a->selection=gtk_single_selection_new(G_LIST_MODEL(g_object_ref(filtered)));
    gtk_single_selection_set_autoselect(a->selection,FALSE);
    gtk_single_selection_set_can_unselect(a->selection,TRUE);
    GtkListItemFactory *factory=gtk_signal_list_item_factory_new();
    g_signal_connect(factory,"setup",G_CALLBACK(setup),a); g_signal_connect(factory,"bind",G_CALLBACK(bind_row),a);
    GtkWidget *list=gtk_list_view_new(GTK_SELECTION_MODEL(g_object_ref(a->selection)),factory);

    GtkWidget *scroll=gtk_scrolled_window_new(); gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),list);
    gtk_widget_set_size_request(scroll,350,-1);
    GtkWidget *paned=gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_vexpand(paned,TRUE); gtk_paned_set_start_child(GTK_PANED(paned),scroll);
    gtk_paned_set_position(GTK_PANED(paned),480);
    GtkWidget *detail=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);
    gtk_widget_set_margin_start(detail,20); gtk_widget_set_margin_top(detail,12);
    a->title=gtk_label_new("Select a package"); gtk_label_set_xalign(GTK_LABEL(a->title),0);
    gtk_widget_add_css_class(a->title,"title-1"); gtk_label_set_wrap(GTK_LABEL(a->title),TRUE);
    a->details=gtk_label_new(NULL); gtk_label_set_xalign(GTK_LABEL(a->details),0); gtk_label_set_wrap(GTK_LABEL(a->details),TRUE);
    gtk_label_set_selectable(GTK_LABEL(a->details),TRUE);
    a->install=gtk_button_new_with_label("Install"); gtk_widget_add_css_class(a->install,"suggested-action");
    a->remove=gtk_button_new_with_label("Remove"); gtk_widget_add_css_class(a->remove,"destructive-action");
    a->icon=gtk_image_new_from_icon_name("package-x-generic"); gtk_image_set_pixel_size(GTK_IMAGE(a->icon),64);
    GtkWidget *header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,16);
    gtk_widget_set_hexpand(a->title,TRUE);
    gtk_box_append(GTK_BOX(header),a->icon); gtk_box_append(GTK_BOX(header),a->title);
    gtk_box_append(GTK_BOX(detail),header); gtk_box_append(GTK_BOX(detail),a->details);
    GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
    gtk_box_append(GTK_BOX(actions),a->install); gtk_box_append(GTK_BOX(actions),a->remove);
    gtk_box_append(GTK_BOX(detail),actions);
    gtk_paned_set_end_child(GTK_PANED(paned),detail); gtk_box_append(GTK_BOX(root),paned);
    a->status=gtk_label_new(NULL); gtk_label_set_wrap(GTK_LABEL(a->status),TRUE); gtk_label_set_xalign(GTK_LABEL(a->status),0);
    gtk_widget_add_css_class(a->status,"dim-label"); gtk_box_append(GTK_BOX(root),a->status);
    g_signal_connect(filtered,"items-changed",G_CALLBACK(update_count),a);
    g_signal_connect(a->search,"search-changed",G_CALLBACK(filter_changed),a);
    g_signal_connect(a->scope,"notify::selected",G_CALLBACK(scope_changed),a);
    g_signal_connect(a->selection,"notify::selected-item",G_CALLBACK(selection_changed),a);
    g_signal_connect(a->refresh,"clicked",G_CALLBACK(reload),a);
    g_signal_connect(a->install,"clicked",G_CALLBACK(transaction),a);
    g_signal_connect(a->remove,"clicked",G_CALLBACK(transaction),a);
    g_signal_connect(a->update,"clicked",G_CALLBACK(transaction),a);
    gtk_search_entry_set_key_capture_widget(GTK_SEARCH_ENTRY(a->search),GTK_WIDGET(a->window));
    gtk_window_present(a->window); reload(NULL,a);
}
int main(int argc,char **argv) {
    App a={0};
    GtkApplication *app=gtk_application_new("io.swiftpkg.Manager",G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app,"activate",G_CALLBACK(activate),&a);
    int status=g_application_run(G_APPLICATION(app),argc,argv);
    g_object_unref(app);
    return status;
}
