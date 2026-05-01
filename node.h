/*
 * node.h — CSE320 TCP Congestion Control Simulation
 *
 * Students: 20220808044, 20220808032
 * Algorithm selection: (20220808044 + 20220808032) % 3 = 2 → TCP NewReno
 *
 * Supported algorithms: TCP Tahoe, TCP Reno, TCP NewReno
 */

#ifndef NODE_H
#define NODE_H

#define MAX_NEIGHBORS 16
#define MAX_LINE      256

/* ------------------------------------------------------------------ */
/* Enumerations                                                         */
/* ------------------------------------------------------------------ */

typedef enum {
    ALG_TAHOE   = 0,
    ALG_RENO,
    ALG_NEWRENO,
    ALG_UNKNOWN
} Algorithm;

typedef enum {
    SLOW_START           = 0,
    CONGESTION_AVOIDANCE,
    FAST_RECOVERY
} CCState;

/* ------------------------------------------------------------------ */
/* Network topology structures (config file)                           */
/* ------------------------------------------------------------------ */

typedef struct {
    char id;
    char ip[64];
    int  port;
    int  cost;
} Neighbor;

typedef struct {
    char     node_id;
    int      port;
    Neighbor neighbors[MAX_NEIGHBORS];
    int      neighbor_count;
} NodeConfig;

#define MAX_NODES 6
#define MAX_EVENTS 128

typedef enum {
    EVT_ACK = 0,
    EVT_DUPACK,
    EVT_TIMEOUT,
    EVT_PARTIALACK,
    EVT_FULLACK
} PacketEventType;

typedef struct {
    PacketEventType type;
    int             ack_no;
    int             event_id;
    int             timestamp;
    int             timeout_ms;
} PacketEvent;

typedef struct {
    NodeConfig nodes[MAX_NODES];
    int        node_count;
} Topology;

/* ------------------------------------------------------------------ */
/* TCP congestion-control state                                         */
/* ------------------------------------------------------------------ */

typedef struct {
    Algorithm algorithm;
    CCState   state;
    double    cwnd;         /* congestion window (in MSS units)        */
    double    ssthresh;     /* slow-start threshold                    */
    int       dup_ack_count;
    int       round;

    /* NewReno-specific fields */
    int       recovery_point; /* highest seq sent when entering Fast Recovery */
    int       last_ack;       /* last ACK number seen                         */
} TCPState;

/* ------------------------------------------------------------------ */
/* Function prototypes                                                  */
/* ------------------------------------------------------------------ */

int          load_config      (const char *filename, NodeConfig *config);

Algorithm    parse_algorithm  (const char *name);
const char  *algorithm_name   (Algorithm algorithm);
const char  *state_name       (CCState state);

void  init_tcp            (TCPState *tcp, Algorithm algorithm);
void  on_ack              (TCPState *tcp, int ack_no);
void  on_duplicate_ack    (TCPState *tcp, int ack_no);
void  on_timeout          (TCPState *tcp);
void  on_partial_ack      (TCPState *tcp, int ack_no);
void  on_full_ack         (TCPState *tcp, int ack_no);

#endif /* NODE_H */
