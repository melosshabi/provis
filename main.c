#include <cairo.h>
#include <gio/gio.h>
#include <gtk/gtk.h>
#include <dirent.h>

typedef struct Process Process; // forward declare

struct Process {
    int pid;
    int ppid;
    char name[256];
    Process **children;  // now Process is already known
    int child_count;
    int child_capacity;
};
typedef struct {
    Process *processes;
    int count;
    int capacity;
} ProcessList;
typedef struct {
    ProcessList *list;
    Process *root;
    int selected_pid;
    GtkWidget *drawing;
} AppData;

void add_process(ProcessList *list, Process p){
    if(list->count == list->capacity){
        list->capacity = list->capacity == 0 ? 16 : list->capacity * 2;
        list->processes = realloc(list->processes, list->capacity * sizeof(Process));
    }
    list->processes[list->count++] = p;
}
void add_child(Process *parent, Process *child){
    if(parent->child_count == parent->child_capacity){
        parent->child_capacity = parent->child_capacity == 0 ? 4 : parent->child_capacity * 2;
        parent->children = realloc(parent->children, parent->child_capacity * sizeof(Process * ));
    }
    parent->children[parent->child_count++] = (struct Process *)child;
}
Process *find_process(ProcessList *list, int pid){
    for(int i = 0; i < list->count; i++){
        if(list->processes[i].pid == pid){
            return &list->processes[i];
        }
    }
    return NULL;
}
void build_tree(ProcessList *list){
    for(int i = 0; i < list->count; i++){
        Process *p = &list->processes[i];
        if(p->ppid == 0) continue;
        Process *parent = find_process(list, p->ppid);
        if(parent != NULL){
            add_child(parent, p);
        }
    }
}
void print_tree(struct Process *p, int depth){
    for(int i = 0; i < depth; i++) g_print(" ");
    g_print("[%d] %s (%d children)\n", p->pid, p->name, p->child_count);
    for(int i = 0; i < p->child_count; i++){
        print_tree(p->children[i], depth + 1);
    }
}
void free_processes_list(ProcessList *list){
    for(int i = 0; i < list->count; i++){
        free(list->processes[i].children);
    }
    free(list->processes);
    list->processes = NULL;
    list->count = 0;
    list->capacity = 0;
}
void read_processes(ProcessList *list){
    DIR *proc = opendir("/proc");
    if(proc == NULL) return;
    struct dirent *entry;
    while((entry = readdir(proc)) != NULL){
        if(entry->d_type == DT_DIR){
            char *end;
            // Convert string to long
            long pid = strtol(entry->d_name, &end, 10);
            if(*end == '\0'){
                char path[256];
                snprintf(path, sizeof(path), "/proc/%ld/status", pid);
                FILE *file = fopen(path, "r");
                if(file == NULL) continue;

                Process p = {0};
                p.pid = pid;
                char line[256];
                while(fgets(line, sizeof(line), file)){
                    // strncmp returns 0 if the first 5 characters match "Name:"
                    if(strncmp(line, "Name:", 5) == 0){
                        // Read from line the string Name: plus 255 string characters into p.name
                        sscanf(line, "Name:\t%255s", p.name);
                    }else if(strncmp(line, "PPid:", 5) == 0){
                        sscanf(line, "PPid:\t%d", &p.ppid);
                    }
                }
                fclose(file);
                add_process(list, p);
            }
        }
    }
    closedir(proc);
}
#define NODE_WIDTH 180
#define NODE_HEIGHT 40
#define H_GAP 20
#define V_GAP 60

int measure_tree(Process *p){
    if(p->child_count == 0) return NODE_WIDTH;
    int total = 0;
    for(int i = 0; i < p->child_count; i++){
        total += measure_tree(p->children[i]);
        if(i < p->child_count - 1) total+= H_GAP;
    }
    return total;
}
void draw_tree(cairo_t *cr, Process *p, double x, double y){
    int subtree_width = measure_tree(p);
    double node_x = x + (subtree_width - NODE_WIDTH) / 2.0;
    cairo_set_source_rgb(cr, 0.2, 0.4, 0.8);
    cairo_rectangle(cr, node_x, y, NODE_WIDTH, NODE_HEIGHT);
    cairo_fill(cr);

    cairo_set_source_rgb(cr, 1,1,1);
    cairo_move_to(cr, node_x + 8, y + 15);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11);

    char label[64];
    snprintf(label, sizeof(label), "%s", p->name);
    cairo_show_text(cr, label);

    cairo_move_to(cr, node_x + 8, y + 30);
    cairo_set_font_size(cr, 10);
    cairo_set_source_rgb(cr, 0.8, 0.9, 1.0);
    snprintf(label, sizeof(label), "PID %d", p->pid);
    cairo_show_text(cr, label);

    double child_x = x;
    double child_y = y + NODE_HEIGHT + V_GAP;
    for(int i = 0; i < p->child_count; i++){
        int child_w = measure_tree(p->children[i]);
        double child_node_x = child_x + (child_w - NODE_WIDTH) / 2.0;
        cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, node_x + NODE_WIDTH / 2.0, y + NODE_HEIGHT);
        cairo_line_to(cr, child_node_x + NODE_WIDTH / 2.0, child_y);
        cairo_stroke(cr);

        draw_tree(cr, p->children[i], child_x, child_y);
        child_x += child_w + H_GAP;
    }
}
void on_draw(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer user_data){
    AppData *data = user_data;
    if(data->root == NULL) return;
    cairo_set_source_rgb(cr, 0.1, 0.1, 0.1);
    cairo_paint(cr);
    draw_tree(cr, data->root, 20, 20);
}
gboolean on_timer(gpointer user_data) {
    AppData *data = user_data;

    free_processes_list(data->list);
    read_processes(data->list);
    build_tree(data->list);

    data->root = find_process(data->list, 1);

    gtk_widget_queue_draw(data->drawing);
    return G_SOURCE_CONTINUE;
}
void activate(GApplication *app, gpointer *user_data){
    ProcessList *list = calloc(1, sizeof(ProcessList));
    read_processes(list);
    build_tree(list);
    AppData *data = calloc(1, sizeof(AppData));
    data->list = list;
    data->root = find_process(list, 1);

    int tree_w = data->root ? measure_tree(data->root) + 40 : 2000;

    GtkWidget *window = gtk_application_window_new(GTK_APPLICATION(app));
    gtk_window_set_title(GTK_WINDOW(window), "Process Visualizer");
    gtk_window_set_default_size(GTK_WINDOW(window), 1024, 768);

    GtkWidget *scroll = gtk_scrolled_window_new();
    GtkWidget *drawing = gtk_drawing_area_new();
    data->drawing = drawing;
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(drawing), tree_w);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(drawing), 4000);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(drawing), on_draw, data, NULL);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), drawing);
    gtk_window_set_child(GTK_WINDOW(window), scroll);
    g_timeout_add_seconds(3, on_timer, data);
    gtk_window_present(GTK_WINDOW(window));
}
int main(int argc, char **argv){
    GtkApplication *app = gtk_application_new("com.provis", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return 0;
}
