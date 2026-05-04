CSE 320 — Computer Networks
Programming Assignment: TCP Congestion Control Algorithms Comparison
======================================================================

Authors
-------
  Student 1 ID : 20220808044 Nisa Nur Kaya  
  Student 2 ID : 20220808032 İsa Ölmez

Algorithm Selection
-------------------
  Formula   : (student1_id + student2_id) % 3
  Calculation: (20220808044 + 20220808032) % 3 = 2
  Result     : 2  →  TCP NewReno  (primary algorithm)

  All three algorithms are implemented and can be selected at runtime.

----------------------------------------------------------------------
Compile
----------------------------------------------------------------------

  gcc node.c -o node

  (Windows with MinGW)
  gcc node.c -o node.exe

----------------------------------------------------------------------
Run Format
----------------------------------------------------------------------

  ./node <config_file> <algorithm> <event_file>

  Algorithms  : tahoe | reno | newreno
  Config files: A.conf, B.conf, C.conf, D.conf, E.conf, F.conf

----------------------------------------------------------------------
Demo Commands (required for video)
----------------------------------------------------------------------

  # Reno
  ./node A.conf reno   events/example_events.txt

  # NewReno  (primary / selected algorithm)
  ./node A.conf newreno events/example_events.txt

  # Tahoe
  ./node A.conf tahoe  events/example_events.txt

  # Timeout test (all algorithms)
  ./node A.conf tahoe   events/timeout_test.txt
  ./node A.conf reno    events/timeout_test.txt
  ./node A.conf newreno events/timeout_test.txt

  # Triple duplicate ACK test
  ./node A.conf tahoe   events/duplicate_ack_test.txt
  ./node A.conf reno    events/duplicate_ack_test.txt
  ./node A.conf newreno events/duplicate_ack_test.txt

  # NewReno partial ACK demo (shows unique NewReno behaviour)
  ./node A.conf newreno events/newreno_partial_ack_test.txt

----------------------------------------------------------------------
Event File Format
----------------------------------------------------------------------

  ACK        <n>   New (cumulative) ACK
  DUPACK     <n>   Duplicate ACK
  TIMEOUT          Retransmission timeout
  PARTIALACK <n>   Partial ACK during Fast Recovery (NewReno)
  FULLACK    <n>   Full ACK during Fast Recovery (NewReno)

  Lines beginning with '#' are comments and are ignored.

----------------------------------------------------------------------
Algorithm Descriptions
----------------------------------------------------------------------

TCP Tahoe
  - Slow Start      : cwnd doubles each round (cwnd += 1 per ACK)
  - Congestion Avoid: cwnd grows linearly (cwnd += 1/cwnd per ACK)
  - Triple dup ACK  : ssthresh = cwnd/2, cwnd = 1, back to Slow Start
  - Timeout         : ssthresh = cwnd/2, cwnd = 1, back to Slow Start
  - Key point       : Tahoe treats triple dup ACK the same as a timeout.
                      It always resets cwnd to 1 MSS.

TCP Reno
  - Same Slow Start and Congestion Avoidance as Tahoe.
  - Fast Retransmit : On 3rd dup ACK, immediately retransmit lost segment.
  - Fast Recovery   : ssthresh = cwnd/2, cwnd = ssthresh + 3
                      Additional dup ACKs → cwnd += 1 (window inflation)
                      New ACK → cwnd = ssthresh, exit to Congestion Avoidance
  - Timeout         : Same as Tahoe (cwnd = 1, Slow Start)
  - Key difference from Tahoe: avoids full cwnd reset on dup ACKs;
    stays close to the network's capacity.

TCP NewReno (PRIMARY — assigned algorithm)
  - All of Reno's behaviour, plus:
  - Partial ACK handling inside Fast Recovery:
      * If the recovery ACK does NOT cover all segments sent before
        the loss (recovery_point), it is a "partial ACK".
        → Retransmit the next missing segment, stay in Fast Recovery.
        → Console prints: "partial ACK; retransmit next segment; stay in Fast Recovery"
      * If the recovery ACK covers recovery_point it is a "full ACK".
        → cwnd = ssthresh, exit to Congestion Avoidance.
        → Console prints: "full ACK; exit Fast Recovery → Congestion Avoidance"
  - Key difference from Reno: Reno exits Fast Recovery on ANY new ACK;
    NewReno stays in Fast Recovery until ALL losses in the window are
    acknowledged, which is more efficient when multiple segments are lost.

----------------------------------------------------------------------
Test Scenario Explanations
----------------------------------------------------------------------

Timeout Test (events/timeout_test.txt)
  - ACKs 1-8 show exponential Slow Start growth.
  - TIMEOUT triggers hard reset: ssthresh = cwnd/2, cwnd = 1.
  - Post-timeout ACKs show recovery from cwnd = 1.
  - All three algorithms behave identically on timeout.

Triple Duplicate ACK Test (events/duplicate_ack_test.txt)
  - ACKs 1-5 grow cwnd in Slow Start.
  - Three DUPACK events trigger Fast Retransmit.
  - Tahoe  : cwnd → 1, Slow Start (same as timeout).
  - Reno   : cwnd → ssthresh + 3, Fast Recovery.
  - NewReno: same as Reno (difference shows in partial ACK phase).

NewReno Partial ACK Test (events/newreno_partial_ack_test.txt)
  - ACKs 1-4 grow cwnd; then 3 dup ACKs enter Fast Recovery.
  - PARTIALACK 5 : only segment 5 acknowledged → stay in Fast Recovery.
  - PARTIALACK 6 : segment 6 acknowledged but window not fully covered.
  - FULLACK 8    : all losses covered → exit Fast Recovery.
  - This scenario CANNOT be reproduced with Tahoe or Reno correctly.

----------------------------------------------------------------------
Config File Format
----------------------------------------------------------------------

  First line : <NodeID> <Port>
  Other lines: <NeighborID> <IP> <Port> <Cost>

  Example (A.conf):
    A 5001
    B 127.0.0.1 5002 4
    C 127.0.0.1 5003 7
    D 127.0.0.1 5004 13
    F 127.0.0.1 5006 5

----------------------------------------------------------------------
Output Format
----------------------------------------------------------------------

  Round | Event        | ACK      | cwnd       | ssthresh     | State                  | Explanation

  Every line shows one event and the resulting cwnd/ssthresh/state.
  Forwarding logs are also printed for each event, e.g. "[A] Destination D, next hop B".

----------------------------------------------------------------------
Nodes & Topology (six-node network)
----------------------------------------------------------------------

  Nodes: A (5001), B (5002), C (5003), D (5004), E (5005), F (5006)
  Config files: A.conf, B.conf, C.conf, D.conf, E.conf, F.conf

  The config files are loaded at startup and the node ID / port /
  neighbor list is printed to the console before the simulation begins.
  The congestion control simulation then runs independently of
  the actual network sockets (simulation only).
