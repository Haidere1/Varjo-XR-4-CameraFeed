# Varjo VST Camera Integration (Unreal Engine)

This project demonstrates how to fetch the Varjo headset camera feed (VST – Video See-Through) inside Unreal Engine and use it as a real-time texture.

The goal is to replicate a VST-like effect similar to what is available in Varjo Base, by streaming the headset’s camera feed into the engine and rendering it via a texture/render target.

## 🚀 Features

- Fetches Varjo camera feed using Varjo SDK datastream API  
- Streams Distorted Color feed (left/right eye selectable)  
- Converts NV12 camera frames to BGRA format  
- Updates Unreal Engine `UTexture2D` in real-time  
- Outputs to a Render Target for further processing (materials, compositing, etc.)  

## 🧠 How It Works

- Initializes a Varjo session and starts a datastream  
- Locks camera buffers and processes the latest frame  
- Converts NV12 → BGRA on CPU  
- Updates a transient texture in Unreal  
- Optionally copies texture to a render target for in-engine use  

Core implementation can be found in:  
`VarjoVSTCameraActor.cpp`

## ⚙️ Setup Instructions

1. **Varjo SDK**
   - Install Varjo SDK
   - Ensure Varjo Base is running and headset is connected

2. **Project Setup**
   - Create a folder named `ThirdParty` in your Unreal project directory
   - Place required Varjo SDK headers and libraries inside it

3. **Build Configuration**
   - Update your `.Build.cs` file to include:
     - Varjo headers
     - Varjo libraries
     - D3D11 dependencies (Windows)

4. **Usage**
   - Add `AVarjoVSTCameraActor` to your scene
   - Assign a `RenderTarget` if needed
   - Toggle left/right channel if required

## ⚠️ Notes

- Currently uses CPU-based NV12 → BGRA conversion (can be optimized via GPU)
- Designed for Windows platform (D3D11)
- Still under development — goal is to achieve a full VST pipeline similar to Varjo Base

## 📌 Status

Work in progress — actively refining performance, synchronization, and rendering pipeline.

## 🛠 Tech Stack

- Unreal Engine (C++)
- Varjo SDK (Datastream API)
- D3D11 (Windows)
