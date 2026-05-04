/*
 * node.c — CSE320 Computer Networks Programming Assignment
 *          TCP Congestion Control Algorithms Comparison
 *
 * Students : 20220808044, 20220808032
 * Algorithm: (20220808044 + 20220808032) % 3 = 2  →  TCP NewReno (primary)
 *
 * Compile  : gcc node.c -o node
 * Run      : ./node <config_file> <algorithm> <event_file>
 *
 * Examples :
 *   ./node A.conf tahoe   events/example_events.txt
 *   ./node A.conf reno    events/example_events.txt
 *   ./node A.conf newreno events/example_events.txt
 *
 * Supported algorithms : tahoe | reno | newreno
 *
 * Supported event tokens in event files:
 *   ACK       <n>   — new (cumulative) ACK
 *   DUPACK    <n>   — duplicate ACK
 *   TIMEOUT         — retransmission timeout
 *   PARTIALACK <n>  — partial ACK during Fast Recovery (NewReno)
 *   FULLACK    <n>  — full ACK during Fast Recovery (NewReno)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "node.h"

/* ================================================================== */
/* Helper: algorithm / state name strings                              */
/* ================================================================== */

Algorithm parse_algorithm(const char *name)
{
    if (strcmp(name, "tahoe")   == 0) return ALG_TAHOE;
    if (strcmp(name, "reno")    == 0) return ALG_RENO;
    if (strcmp(name, "newreno") == 0) return ALG_NEWRENO;
    return ALG_UNKNOWN;
}

const char *algorithm_name(Algorithm algorithm)
{
    switch (algorithm) {
        case ALG_TAHOE:   return "TCP Tahoe";
        case ALG_RENO:    return "TCP Reno";
        case ALG_NEWRENO: return "TCP NewReno";
        default:          return "Unknown";
    }
}

const char *state_name(CCState state)
{
    switch (state) {
        case SLOW_START:           return "Slow Start";
        case CONGESTION_AVOIDANCE: return "Congestion Avoidance";
        case FAST_RECOVERY:        return "Fast Recovery";
        default:                   return "Unknown";
    }
}

/* ================================================================== */
/* Config file loader                                                   */
/* ================================================================== */

/*
 * load_config – parse a .conf file.
 *
 * Format:
 *   NodeID  Port
 *   NeighborID  IP  Port  Cost
 *   ...
 * Lines beginning with '#' or blank lines are ignored.
 */
int load_config(const char *filename, NodeConfig *config)
{
    FILE *fp = fopen(filename, "r");
    if (!fp) {
        return 0;
    }

    char line[MAX_LINE];
    config->neighbor_count = 0;

    /* First non-comment line: node ID and port */
    while (fgets(line, sizeof(line), fp)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (sscanf(line, " %c %d", &config->node_id, &config->port) == 2)
            break;
    }

    /* Remaining non-comment lines: neighbors */
    while (fgets(line, sizeof(line), fp)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (config->neighbor_count >= MAX_NEIGHBORS) {
            printf("Too many neighbors. Increase MAX_NEIGHBORS.\n");
            fclose(fp);
            return 0;
        }
        Neighbor *n = &config->neighbors[config->neighbor_count];
        if (sscanf(line, " %c %63s %d %d", &n->id, n->ip, &n->port, &n->cost) == 4)
            config->neighbor_count++;
    }

    fclose(fp);
    return 1;
}

/* ================================================================== */
/* Topology / routing helpers                                           */
/* ================================================================== */

static int find_node_index(const Topology *topo, char node_id)
{
    int i;
    for (i = 0; i < topo->node_count; i++) {
        if (topo->nodes[i].node_id == node_id)
            return i;
    }
    return -1;
}

static int load_topology(Topology *topo)
{
    const char *files[MAX_NODES] = { "A.conf", "B.conf", "C.conf",
                                     "D.conf", "E.conf", "F.conf" };
    int i;

    topo->node_count = 0;
    for (i = 0; i < MAX_NODES; i++) {
        if (!load_config(files[i], &topo->nodes[i])) {
            printf("Could not load topology config file: %s\n", files[i]);
            return 0;
        }
        topo->node_count++;
    }
    return 1;
}



/* ================================================================== */
/* compute_full_path – returns ordered path array src→…→dst           */
/* ================================================================== */

static int compute_full_path(const Topology *topo, char src, char dst,
                              char path_out[], int max_path)
{
    int dist[MAX_NODES];
    int prev[MAX_NODES];
    int visited[MAX_NODES];
    int i, j;
    int src_idx = find_node_index(topo, src);
    int dst_idx = find_node_index(topo, dst);

    if (src_idx < 0 || dst_idx < 0) return 0;

    for (i = 0; i < topo->node_count; i++) {
        dist[i] = 1000000; prev[i] = -1; visited[i] = 0;
    }
    dist[src_idx] = 0;

    for (i = 0; i < topo->node_count; i++) {
        int u = -1, best = 1000000;
        for (j = 0; j < topo->node_count; j++)
            if (!visited[j] && dist[j] < best) { best = dist[j]; u = j; }
        if (u < 0) break;
        visited[u] = 1;
        if (u == dst_idx) break;
        for (j = 0; j < topo->nodes[u].neighbor_count; j++) {
            char nid  = topo->nodes[u].neighbors[j].id;
            int  cost = topo->nodes[u].neighbors[j].cost;
            int  v    = find_node_index(topo, nid);
            if (v < 0 || visited[v]) continue;
            if (dist[u] + cost < dist[v]) { dist[v] = dist[u] + cost; prev[v] = u; }
        }
    }

    if (dist[dst_idx] >= 1000000) return 0;

    int stack[MAX_NODES], slen = 0;
    for (i = dst_idx; i != -1; i = prev[i])
        stack[slen++] = i;

    int len = 0;
    for (i = slen - 1; i >= 0 && len < max_path; i--)
        path_out[len++] = topo->nodes[stack[i]].node_id;

    return len;
}

/* ================================================================== */
/* simulate_send – prints full hop-by-hop forwarding trace            */
/* ================================================================== */

static void simulate_send(const Topology *topo, const NodeConfig *config,
                           char dst, const char *message)
{
    char src = config->node_id;
    char path[MAX_NODES];
    int  len, i;

    if (src == dst) {
        printf("[%c] Destination %c is local: %s\n", src, dst, message);
        return;
    }

    len = compute_full_path(topo, src, dst, path, MAX_NODES);
    if (len < 2) {
        printf("[%c] No route to destination %c\n", src, dst);
        return;
    }

    printf("[%c] Destination %c, next hop %c\n", path[0], dst, path[1]);
    for (i = 1; i < len - 1; i++)
        printf("[%c] Forwarding message from %c to %c, next hop %c\n",
               path[i], src, dst, path[i + 1]);
    printf("[%c] Received message from %c: %s\n", dst, src, message);
}

/* ================================================================== */
/* print_routing_table – Dijkstra from src, print all destinations    */
/* ================================================================== */

static void print_routing_table(const Topology *topo, char src)
{
    int dist[MAX_NODES], prev[MAX_NODES], visited[MAX_NODES];
    int i, j;
    int src_idx = find_node_index(topo, src);

    for (i = 0; i < topo->node_count; i++) {
        dist[i] = 1000000; prev[i] = -1; visited[i] = 0;
    }
    dist[src_idx] = 0;

    for (i = 0; i < topo->node_count; i++) {
        int u = -1, best = 1000000;
        for (j = 0; j < topo->node_count; j++)
            if (!visited[j] && dist[j] < best) { best = dist[j]; u = j; }
        if (u < 0) break;
        visited[u] = 1;
        for (j = 0; j < topo->nodes[u].neighbor_count; j++) {
            char nid  = topo->nodes[u].neighbors[j].id;
            int  cost = topo->nodes[u].neighbors[j].cost;
            int  v    = find_node_index(topo, nid);
            if (v < 0 || visited[v]) continue;
            if (dist[u] + cost < dist[v]) { dist[v] = dist[u] + cost; prev[v] = u; }
        }
    }

    printf("Routing table for node %c\n", src);
    printf("%-13s %-10s %-6s %s\n", "Destination", "Next Hop", "Cost", "Path");
    printf("---------------------------------------------------\n");

    for (i = 0; i < topo->node_count; i++) {
        char dst = topo->nodes[i].node_id;

        if (dst == src) {
            printf("%-13c %-10s %-6d %c\n", dst, "-", 0, src);
            continue;
        }
        if (dist[i] >= 1000000) {
            printf("%-13c %-10s %-6s %s\n", dst, "-", "inf", "unreachable");
            continue;
        }

        int stack[MAX_NODES], slen = 0;
        for (j = i; j != -1; j = prev[j]) stack[slen++] = j;

        char next_hop = (slen >= 2) ? topo->nodes[stack[slen - 2]].node_id : src;

        char path_str[64] = {0};
        char tmp[4] = {0};
        for (j = slen - 1; j >= 0; j--) {
            if (j < slen - 1) strncat(path_str, " -> ", sizeof(path_str) - strlen(path_str) - 1);
            tmp[0] = topo->nodes[stack[j]].node_id;
            strncat(path_str, tmp, sizeof(path_str) - strlen(path_str) - 1);
        }

        printf("%-13c %-10c %-6d %s\n", dst, next_hop, dist[i], path_str);
    }
    printf("\n");
}

static int parse_event_file(const char *event_file,
                            PacketEvent events[],
                            int max_events)
{
    FILE *fp = fopen(event_file, "r");
    if (!fp) {
        printf("Could not open event file: %s\n", event_file);
        return -1;
    }

    char token[32];
    int ack_no;
    int count = 0;

    while (fscanf(fp, "%31s", token) == 1) {
        if (token[0] == '#') {
            char rest[MAX_LINE];
            fgets(rest, sizeof(rest), fp);
            continue;
        }

        if (count >= max_events) {
            printf("Event file contains too many events.\n");
            fclose(fp);
            return -1;
        }

        PacketEvent *event = &events[count];
        event->event_id   = count + 1;
        event->timestamp  = count + 1;
        event->timeout_ms = 0;
        event->ack_no     = 0;

        if (strcmp(token, "ACK") == 0) {
            if (fscanf(fp, "%d", &ack_no) != 1) {
                printf("Malformed ACK event.\n");
                fclose(fp);
                return -1;
            }
            event->type   = EVT_ACK;
            event->ack_no = ack_no;
        } else if (strcmp(token, "DUPACK") == 0) {
            if (fscanf(fp, "%d", &ack_no) != 1) {
                printf("Malformed DUPACK event.\n");
                fclose(fp);
                return -1;
            }
            event->type   = EVT_DUPACK;
            event->ack_no = ack_no;
        } else if (strcmp(token, "TIMEOUT") == 0) {
            event->type       = EVT_TIMEOUT;
            event->timeout_ms = 1000;
        } else if (strcmp(token, "PARTIALACK") == 0) {
            if (fscanf(fp, "%d", &ack_no) != 1) {
                printf("Malformed PARTIALACK event.\n");
                fclose(fp);
                return -1;
            }
            event->type   = EVT_PARTIALACK;
            event->ack_no = ack_no;
        } else if (strcmp(token, "FULLACK") == 0) {
            if (fscanf(fp, "%d", &ack_no) != 1) {
                printf("Malformed FULLACK event.\n");
                fclose(fp);
                return -1;
            }
            event->type   = EVT_FULLACK;
            event->ack_no = ack_no;
        } else {
            printf("Unknown event token: %s\n", token);
            fclose(fp);
            return -1;
        }

        count++;
    }

    fclose(fp);
    return count;
}

/* ================================================================== */
/* TCP state initialisation                                             */
/* ================================================================== */

void init_tcp(TCPState *tcp, Algorithm algorithm)
{
    tcp->algorithm      = algorithm;
    tcp->state          = SLOW_START;
    tcp->cwnd           = 1.0;
    tcp->ssthresh       = 16.0;
    tcp->dup_ack_count  = 0;
    tcp->round          = 0;
    tcp->recovery_point = 0;
    tcp->last_ack       = 0;
}

/* ================================================================== */
/* Output helper                                                        */
/* ================================================================== */

/*
 * print_tcp_status – print one row of the trace table.
 *
 * Columns: Round | Event | ACK | cwnd | ssthresh | State | Explanation
 */
static void print_tcp_status(TCPState *tcp,
                              const char *event,
                              int         ack_no,
                              const char *note)
{
    printf("%5d | %-10s | ACK=%-4d | cwnd=%6.2f | ssthresh=%6.2f | %-22s | %s\n",
           tcp->round,
           event,
           ack_no,
           tcp->cwnd,
           tcp->ssthresh,
           state_name(tcp->state),
           note);
}

/* ================================================================== */
/* Congestion-control event handlers                                    */
/* ================================================================== */

/* ------------------------------------------------------------------ */
/* on_ack – new (non-duplicate) ACK received                           */
/* ------------------------------------------------------------------ */
/*
 * Tahoe / Reno / NewReno behaviour on a normal ACK:
 *   Slow Start         : cwnd += 1  (exponential growth)
 *                        If cwnd >= ssthresh → switch to Congestion Avoidance
 *   Congestion Avoidance: cwnd += 1/cwnd  (additive increase)
 *   Fast Recovery (Reno): full ACK → cwnd = ssthresh, exit to Congestion Avoidance
 *   Fast Recovery (NewReno): ACK that does NOT cover recovery_point
 *                             is treated as a partial ACK (see on_partial_ack).
 *                             ACK >= recovery_point is a full ACK.
 */
void on_ack(TCPState *tcp, int ack_no)
{
    tcp->round++;
    tcp->last_ack = ack_no;

    if (tcp->state == FAST_RECOVERY) {
        /* --- NewReno: distinguish partial vs full ACK automatically --- */
        if (tcp->algorithm == ALG_NEWRENO) {
            if (ack_no < tcp->recovery_point) {
                /* Partial ACK: advances window but doesn't cover all lost data */
                tcp->ssthresh = tcp->cwnd / 2.0;
                if (tcp->ssthresh < 2.0) tcp->ssthresh = 2.0;
                tcp->cwnd           = tcp->ssthresh + 3.0;
                tcp->dup_ack_count  = 0;
                /* Stay in Fast Recovery and retransmit next missing segment */
                print_tcp_status(tcp, "ACK(partial)", ack_no,
                    "partial ACK; retransmit next segment; stay in Fast Recovery");
            } else {
                /* Full ACK: all lost data acknowledged → exit Fast Recovery */
                tcp->cwnd          = tcp->ssthresh;
                tcp->state         = CONGESTION_AVOIDANCE;
                tcp->dup_ack_count = 0;
                print_tcp_status(tcp, "ACK(full)", ack_no,
                    "full ACK; exit Fast Recovery → Congestion Avoidance");
            }
        } else {
            /* --- Reno: any ACK in Fast Recovery is treated as full ACK --- */
            tcp->cwnd          = tcp->ssthresh;
            tcp->state         = CONGESTION_AVOIDANCE;
            tcp->dup_ack_count = 0;
            print_tcp_status(tcp, "ACK", ack_no,
                "full ACK; exit Fast Recovery → Congestion Avoidance");
        }
        return;
    }

    /* Reset duplicate-ACK counter on any new ACK */
    tcp->dup_ack_count = 0;

    if (tcp->state == SLOW_START) {
        /* Exponential growth: cwnd doubles each round trip */
        tcp->cwnd += 1.0;
        if (tcp->cwnd >= tcp->ssthresh) {
            tcp->state = CONGESTION_AVOIDANCE;
            print_tcp_status(tcp, "ACK", ack_no,
                "Slow Start → Congestion Avoidance (cwnd reached ssthresh)");
        } else {
            print_tcp_status(tcp, "ACK", ack_no,
                "new ACK; Slow Start: cwnd += 1");
        }
    } else {
        /* Congestion Avoidance: additive increase (cwnd += 1/cwnd per ACK) */
        tcp->cwnd += 1.0 / tcp->cwnd;
        print_tcp_status(tcp, "ACK", ack_no,
            "new ACK; Congestion Avoidance: cwnd += 1/cwnd");
    }
}

/* ------------------------------------------------------------------ */
/* on_duplicate_ack – duplicate ACK received                           */
/* ------------------------------------------------------------------ */
/*
 * Tahoe:
 *   3rd duplicate ACK → ssthresh = cwnd/2, cwnd = 1, Slow Start
 *
 * Reno / NewReno:
 *   1st, 2nd duplicate ACK → just wait (cwnd unchanged)
 *   3rd duplicate ACK → ssthresh = cwnd/2, cwnd = ssthresh+3, Fast Recovery
 *   Additional duplicate ACKs in Fast Recovery → cwnd += 1  (inflate)
 */
void on_duplicate_ack(TCPState *tcp, int ack_no)
{
    tcp->round++;
    tcp->last_ack = ack_no;

    /* Already in Fast Recovery (Reno/NewReno) – inflate cwnd */
    if (tcp->state == FAST_RECOVERY &&
        (tcp->algorithm == ALG_RENO || tcp->algorithm == ALG_NEWRENO))
    {
        tcp->dup_ack_count++;
        tcp->cwnd += 1.0;   /* cwnd inflation for each additional dup ACK */
        print_tcp_status(tcp, "DUPACK", ack_no,
            "additional dup ACK in Fast Recovery; cwnd inflated");
        return;
    }

    tcp->dup_ack_count++;

    if (tcp->dup_ack_count < 3) {
        /* First or second duplicate ACK – just note it */
        print_tcp_status(tcp, "DUPACK", ack_no,
            "duplicate ACK received; waiting for 3rd");
        return;
    }

    /* ---- Third duplicate ACK: congestion detected ---- */
    tcp->ssthresh = tcp->cwnd / 2.0;
    if (tcp->ssthresh < 2.0) tcp->ssthresh = 2.0;

    if (tcp->algorithm == ALG_TAHOE) {
        /* Tahoe: hard reset – treat like a timeout */
        tcp->cwnd  = 1.0;
        tcp->state = SLOW_START;
        tcp->dup_ack_count = 0;
        print_tcp_status(tcp, "DUPACK", ack_no,
            "3 dup ACKs; Tahoe: ssthresh=cwnd/2, cwnd=1, Slow Start");

    } else if (tcp->algorithm == ALG_RENO) {
        /* Reno: Fast Retransmit + Fast Recovery */
        tcp->cwnd  = tcp->ssthresh + 3.0;
        tcp->state = FAST_RECOVERY;
        print_tcp_status(tcp, "DUPACK", ack_no,
            "3 dup ACKs; Reno: ssthresh=cwnd/2, cwnd=ssthresh+3, Fast Recovery");

    } else if (tcp->algorithm == ALG_NEWRENO) {
        /* NewReno: same as Reno to enter Fast Recovery;
           recovery_point records the highest sequence in flight */
        tcp->recovery_point = ack_no + (int)tcp->cwnd; /* estimate */
        tcp->cwnd  = tcp->ssthresh + 3.0;
        tcp->state = FAST_RECOVERY;
        print_tcp_status(tcp, "DUPACK", ack_no,
            "3 dup ACKs; NewReno: ssthresh=cwnd/2, cwnd=ssthresh+3, Fast Recovery");
    }
}

/* ------------------------------------------------------------------ */
/* on_timeout – retransmission timeout                                  */
/* ------------------------------------------------------------------ */
/*
 * All algorithms (Tahoe, Reno, NewReno):
 *   ssthresh = max(cwnd/2, 2)
 *   cwnd     = 1
 *   state    = Slow Start
 */
void on_timeout(TCPState *tcp)
{
    tcp->round++;

    tcp->ssthresh = tcp->cwnd / 2.0;
    if (tcp->ssthresh < 2.0) tcp->ssthresh = 2.0;

    tcp->cwnd          = 1.0;
    tcp->dup_ack_count = 0;
    tcp->state         = SLOW_START;

    print_tcp_status(tcp, "TIMEOUT", 0,
        "timeout: ssthresh=cwnd/2, cwnd=1, reset to Slow Start");
}

/* ------------------------------------------------------------------ */
/* on_partial_ack – explicit PARTIALACK event (NewReno demo helper)    */
/* ------------------------------------------------------------------ */
/*
 * In real TCP NewReno a "partial ACK" is detected by comparing the
 * ACK number with recovery_point.  For demo purposes we also allow
 * the event file to say PARTIALACK <n> directly so the behaviour
 * is always visible regardless of algorithm.
 */
void on_partial_ack(TCPState *tcp, int ack_no)
{
    tcp->round++;
    tcp->last_ack = ack_no;

    if (tcp->state != FAST_RECOVERY) {
        /* Treat like a normal ACK if not in Fast Recovery */
        on_ack(tcp, ack_no);
        return;
    }

    /*
     * NewReno partial ACK handling:
     *   - Retransmit the next missing segment (simulated here).
     *   - Deflate cwnd: set ssthresh = cwnd/2, cwnd = ssthresh + 3.
     *   - Stay in Fast Recovery.
     */
    tcp->ssthresh = tcp->cwnd / 2.0;
    if (tcp->ssthresh < 2.0) tcp->ssthresh = 2.0;
    tcp->cwnd          = tcp->ssthresh + 3.0;
    tcp->dup_ack_count = 0;

    print_tcp_status(tcp, "PARTIALACK", ack_no,
        "partial ACK; retransmit next missing segment; stay in Fast Recovery");
}

/* ------------------------------------------------------------------ */
/* on_full_ack – explicit FULLACK event (NewReno demo helper)          */
/* ------------------------------------------------------------------ */
/*
 * A full ACK covers recovery_point and exits Fast Recovery.
 * cwnd is set to ssthresh and the algorithm returns to
 * Congestion Avoidance.
 */
void on_full_ack(TCPState *tcp, int ack_no)
{
    tcp->round++;
    tcp->last_ack = ack_no;

    if (tcp->state != FAST_RECOVERY) {
        /* Outside Fast Recovery – treat as a regular ACK */
        on_ack(tcp, ack_no);
        return;
    }

    tcp->cwnd          = tcp->ssthresh;
    tcp->state         = CONGESTION_AVOIDANCE;
    tcp->dup_ack_count = 0;

    print_tcp_status(tcp, "FULLACK", ack_no,
        "full ACK; exit Fast Recovery → Congestion Avoidance");
}

/* ================================================================== */
/* Config / startup output                                              */
/* ================================================================== */

static void print_config(NodeConfig *config)
{
    int i;
    printf("Node %c listening on port %d\n", config->node_id, config->port);
    printf("Neighbors:\n");
    for (i = 0; i < config->neighbor_count; i++) {
        printf("  %c  %s  port=%d  cost=%d\n",
               config->neighbors[i].id,
               config->neighbors[i].ip,
               config->neighbors[i].port,
               config->neighbors[i].cost);
    }
}

/* ================================================================== */
/* Event-file runner                                                    */
/* ================================================================== */

/*
 * run_event_file – read and execute each event in the file.
 *
 * Supported tokens:
 *   ACK        <n>
 *   DUPACK     <n>
 *   TIMEOUT
 *   PARTIALACK <n>   (explicit NewReno partial ACK)
 *   FULLACK    <n>   (explicit NewReno full ACK)
 */
static int run_event_file(const PacketEvent events[],
                          int event_count,
                          const NodeConfig *config,
                          const Topology *topo,
                          TCPState *tcp)
{
    int i;

    /* Print table header */
    printf("\nCongestion-control trace  [algorithm: %s]\n",
           algorithm_name(tcp->algorithm));
    printf("%-5s | %-12s | %-8s | %-10s | %-12s | %-22s | %s\n",
           "Round", "Event", "ACK", "cwnd", "ssthresh", "State", "Explanation");
    printf("----------------------------------------------------------------------------------------------------"
           "----\n");

    for (i = 0; i < event_count; i++) {
        const PacketEvent *event = &events[i];

        switch (event->type) {
            case EVT_ACK:
                on_ack(tcp, event->ack_no);
                break;
            case EVT_DUPACK:
                on_duplicate_ack(tcp, event->ack_no);
                break;
            case EVT_TIMEOUT:
                on_timeout(tcp);
                break;
            case EVT_PARTIALACK:
                on_partial_ack(tcp, event->ack_no);
                break;
            case EVT_FULLACK:
                on_full_ack(tcp, event->ack_no);
                break;
            default:
                printf("Unknown event type at event %d\n", event->event_id);
                return 0;
        }
    }

    printf("----------------------------------------------------------------------------------------------------"
           "----\n");
    printf("Simulation complete.  Final state: cwnd=%.2f  ssthresh=%.2f  %s\n",
           tcp->cwnd, tcp->ssthresh, state_name(tcp->state));

    return 1;
}

/* ================================================================== */
/* interactive_mode – reads "send <dest> <msg>" commands from stdin   */
/* ================================================================== */

static void interactive_mode(const Topology *topo, const NodeConfig *config)
{
    char line[MAX_LINE];
    char cmd[32];

    printf("--- Interactive Mode [Node %c] ---\n", config->node_id);
    printf("Commands:  send <dest_node> <message>   quit\n\n");
    printf("[%c]> ", config->node_id);
    fflush(stdout);

    while (fgets(line, sizeof(line), stdin)) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';

        if (sscanf(line, "%31s", cmd) != 1) {
            printf("[%c]> ", config->node_id);
            fflush(stdout);
            continue;
        }

        if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
            printf("Bye.\n");
            break;
        }

        if (strcmp(cmd, "send") == 0) {
            char *p = line + strlen("send");
            while (*p == ' ') p++;
            if (*p == '\0') {
                printf("Usage: send <dest_node> <message>\n");
            } else {
                char dest_ch = *p++;
                while (*p == ' ') p++;
                simulate_send(topo, config, dest_ch, p);
            }
        } else {
            printf("Unknown command '%s'. Use: send <dest> <msg>  or  quit\n", cmd);
        }

        printf("[%c]> ", config->node_id);
        fflush(stdout);
    }
}

/* ================================================================== */
/* main                                                                 */
/* ================================================================== */

int main(int argc, char *argv[])
{
    NodeConfig  config;
    Topology    topo;
    TCPState    tcp;
    PacketEvent events[MAX_EVENTS];
    int         event_count;

    if (argc != 2 && argc != 4) {
        printf("Usage  : ./node <config_file> [<algorithm> <event_file>]\n");
        printf("Example: ./node A.conf newreno events/example_events.txt\n");
        printf("         ./node A.conf\n");
        printf("Algorithms: tahoe | reno | newreno\n");
        return 1;
    }

    if (!load_config(argv[1], &config)) {
        printf("Could not load config file: %s\n", argv[1]);
        return 1;
    }

    if (!load_topology(&topo)) {
        return 1;
    }

    printf("=============================================================\n");
    printf("  CSE320 — TCP Congestion Control Simulation\n");
    printf("  Students: 20220808044, 20220808032\n");
    printf("  Algorithm selection: (20220808044 + 20220808032) %% 3 = 2\n");
    printf("=============================================================\n\n");

    print_config(&config);
    print_routing_table(&topo, config.node_id);

    if (argc == 4) {
        Algorithm selected = parse_algorithm(argv[2]);
        if (selected == ALG_UNKNOWN) {
            printf("Invalid algorithm '%s'. Use: tahoe, reno, or newreno\n", argv[2]);
            return 1;
        }

        event_count = parse_event_file(argv[3], events, MAX_EVENTS);
        if (event_count < 0) return 1;

        init_tcp(&tcp, selected);

        printf("Selected algorithm : %s\n", algorithm_name(selected));
        printf("Initial state      : cwnd=%.2f  ssthresh=%.2f  state=%s\n\n",
               tcp.cwnd, tcp.ssthresh, state_name(tcp.state));

        if (!run_event_file(events, event_count, &config, &topo, &tcp))
            return 1;
    }

    interactive_mode(&topo, &config);
    return 0;
}
