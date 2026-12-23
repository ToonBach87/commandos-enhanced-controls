# Developer documentation

Start with [`BUILDING.md`](BUILDING.md). The other documents were written while each feature was developed, in stages; each stage report describes the mechanism, the game facts it relies on, the decisions and the tests. They refer to decisions by number (D1, D2, … in [`decisions.md`](decisions.md)) and to reverse-engineering sections by letter (F.x, G.x in [`../research/reverse_engineering/`](../research/reverse_engineering/README.md)). Some of them mention internal planning documents that are not part of the public repository.

| Topic | Document |
|---|---|
| Scope and design | [`project_scope.md`](project_scope.md), [`controls_design.md`](controls_design.md), [`architecture_options.md`](architecture_options.md) |
| Decisions and their reasons | [`decisions.md`](decisions.md) |
| Proxy DLL, loading, forwarding | [`stage2_proxy_dll.md`](stage2_proxy_dll.md), [`stage2_testing.md`](stage2_testing.md) |
| Wheel cycling | [`stage3_wheel_cycling.md`](stage3_wheel_cycling.md), [`stage3_testing.md`](stage3_testing.md), [`stage32_armed_action_investigation.md`](stage32_armed_action_investigation.md) |
| Target detection, frame order, contextual selection | [`stage4_1_target_detection.md`](stage4_1_target_detection.md), [`stage4_2_architecture.md`](stage4_2_architecture.md), [`stage4_3_contextual_selection.md`](stage4_3_contextual_selection.md), [`stage4_4_player_intent.md`](stage4_4_player_intent.md) |
| Cursor timing, knife disarm, the H-1 hook | [`stage4_5_integration.md`](stage4_5_integration.md), [`stage4_6_cursor_k1_h1.md`](stage4_6_cursor_k1_h1.md) |
| Movement observation, move-and-perform | [`stage5_1_5_2_movement_sequencer.md`](stage5_1_5_2_movement_sequencer.md) |
| Decoy, the H-2 cursor hook, equipment cursors | [`stage5_3_5_4_contextual_decoy.md`](stage5_3_5_4_contextual_decoy.md) |
| Shovel, bodies and carrying | [`stage5_5_contextual_shovel.md`](stage5_5_contextual_shovel.md), [`stage5_6_contextual_body.md`](stage5_6_contextual_body.md) |
| All six commandos, equipment families | [`stage5_7_batch.md`](stage5_7_batch.md), [`stage6_1_batch.md`](stage6_1_batch.md), [`stage6_2_batch.md`](stage6_2_batch.md), [`stage6_3_batch.md`](stage6_3_batch.md) |
| Combat Mode, Group Combat Mode, Zodiac | [`stage6_4_batch.md`](stage6_4_batch.md) |
| Integrated validation | [`stage6_5_validation.md`](stage6_5_validation.md) |
| Camera panning | [`stage7_camera_panning.md`](stage7_camera_panning.md) |
| Configuration, code verification, release readiness | [`stage8_1_release_readiness.md`](stage8_1_release_readiness.md) |
| A possible future "overwatch" feature (research only) | [`overwatch_feasibility.md`](overwatch_feasibility.md) |
