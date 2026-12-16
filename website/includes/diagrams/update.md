```mermaid
flowchart LR
    B["Build and sign<br/>on your machine"] --> U["Upload<br/>the release"]
    U --> R["Roll out to<br/>a few devices"]
    R --> D["Device downloads,<br/>bootloader checks<br/>the signature"]
    D --> T{"Reached the<br/>server?"}
    T -- yes --> K["New firmware stays"]
    T -- no --> O["Old firmware<br/>comes back"]
    K --> W["Widen the rollout"]
```
