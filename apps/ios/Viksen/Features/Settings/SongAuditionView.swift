import SwiftUI

/// TestFlight-only diagnostics, separate from Dimension discovery and the normal player.
struct SongAuditionView: View {
    @Environment(EngineController.self) private var engine
    @Environment(Store.self) private var store
    @State private var selections: [String: [EngineController.AuditionSong]] = [:]
    @State private var dimensionID: String?
    @State private var songID: String?
    @State private var useOrganicSpatial = false

    private var dimensions: [AtmosWorldInfo] {
        engine.worlds.filter { store.hasAccess($0) && !(selections[$0.worldID] ?? []).isEmpty }
    }
    private var dimension: AtmosWorldInfo? { dimensions.first { $0.worldID == dimensionID } }
    private var songs: [EngineController.AuditionSong] { dimensionID.flatMap { selections[$0] } ?? [] }
    private var song: EngineController.AuditionSong? { songs.first { $0.id == songID } }

    var body: some View {
        Group {
            if EngineController.allowsSongAudition {
                List {
                    if dimensions.isEmpty {
                        ContentUnavailableView("No songs available", systemImage: "waveform",
                                               description: Text("Download a Dimension to audition its songs."))
                    } else {
                        Section("Selection") {
                            NavigationLink {
                                List(dimensions, id: \.worldID) { world in
                                    AuditionChoiceRow(title: world.name, selected: dimensionID == world.worldID) {
                                        chooseDimension(world.worldID)
                                    }
                                }
                                .navigationTitle("Choose Dimension")
                            } label: {
                                LabeledContent("Dimension", value: dimension?.name ?? "Choose")
                            }
                            NavigationLink {
                                List {
                                    Section {
                                        ForEach(songs) { track in
                                            AuditionChoiceRow(title: track.title, subtitle: track.role, selected: songID == track.id) {
                                                chooseSong(track.id)
                                            }
                                        }
                                    } header: {
                                        Text(dimension?.name ?? "Songs")
                                    } footer: {
                                        Text("Only songs available on this iPhone appear.")
                                    }
                                }
                                .navigationTitle("Choose Song")
                            } label: {
                                LabeledContent("Song", value: song?.title ?? "Choose")
                            }
                        }
                    }

                    if let audition = engine.songAudition {
                        Section {
                            VStack(alignment: .leading, spacing: 6) {
                                Label("Auditioning", systemImage: "waveform")
                                    .font(.caption.weight(.semibold)).textCase(.uppercase)
                                    .foregroundStyle(Theme.accent)
                                Text(audition.song.title).font(.headline)
                                Text("Pinned for this test session").font(.caption).foregroundStyle(.secondary)
                            }
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .padding(.vertical, 5)
                            .accessibilityElement(children: .combine)
                        }
                    }

                    if song?.supportsOrganicSpatial == true {
                        Section("Spatial mix") {
                            Picker("Spatial mix", selection: $useOrganicSpatial) {
                                Text("Fixed").tag(false)
                                Text("Organic").tag(true)
                            }
                            .pickerStyle(.segmented)
                            .onChange(of: useOrganicSpatial) { _, organic in
                                engine.setAuditionSpatialMix(organic: organic, dimensionID: dimensionID, songID: songID)
                            }
                            Text(engine.canHearOrganicSpatial
                                 ? "Switch while playing. Both mixes use the same 3D audio settings."
                                 : "Connect headphones and enable 3D audio to hear the difference.")
                                .font(.footnote).foregroundStyle(.secondary)
                        }
                    }

                    if let dimension, let song {
                        Section {
                            VStack(spacing: 10) {
                                Button {
                                    engine.playAudition(song, in: dimension, nearLoop: false, organicSpatial: useOrganicSpatial)
                                } label: {
                                    Label("Play from Start", systemImage: "play.fill")
                                        .frame(maxWidth: .infinity, minHeight: 34)
                                }
                                .buttonStyle(.borderedProminent)
                                Button {
                                    engine.playAudition(song, in: dimension, nearLoop: true, organicSpatial: useOrganicSpatial)
                                } label: {
                                    Label("Test Loop", systemImage: "repeat")
                                        .frame(maxWidth: .infinity, minHeight: 34)
                                }
                                .buttonStyle(.bordered)
                            }
                        } footer: {
                            Text("Test Loop starts 15 seconds before the loop point (or at the start for short tracks).")
                        }
                    }

                    if engine.songAudition != nil {
                        Section {
                            Button("Return to Automatic") { engine.returnToAutomatic() }
                                .frame(maxWidth: .infinity, minHeight: 24)
                        } footer: {
                            Text("No listening credit or discoveries during an audition.")
                        }
                    }
                }
            }
        }
        .tint(Theme.accent)
        .navigationTitle("Song Audition")
        .onAppear(perform: refresh)
        .alert("Couldn't audition song", isPresented: Binding(
            get: { engine.lastError != nil },
            set: { if !$0 { engine.lastError = nil } }
        )) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(engine.lastError ?? "")
        }
    }

    private func refresh() {
        selections = Dictionary(uniqueKeysWithValues: engine.worlds.filter { store.hasAccess($0) }
            .map { ($0.worldID, engine.auditionSongs(in: $0)) })
        if dimensionID == nil, let current = engine.songAudition, selections[current.dimensionID]?.contains(current.song) == true {
            dimensionID = current.dimensionID
            chooseSong(current.song.id)
        } else if dimension == nil {
            chooseDimension(dimensions.first(where: { $0.worldID == EngineController.coreDimensionID })?.worldID
                            ?? dimensions.first?.worldID)
        } else if song == nil {
            chooseSong(songs.first?.id)
        }
    }

    private func chooseDimension(_ id: String?) {
        guard id != dimensionID else { return }
        dimensionID = id
        chooseSong(songs.first?.id)
    }

    private func chooseSong(_ id: String?) {
        songID = id
        let current = engine.songAudition
        useOrganicSpatial = current?.dimensionID == dimensionID && current?.song.id == id && engine.auditionOrganicSpatial
    }
}

private struct AuditionChoiceRow: View {
    @Environment(\.dismiss) private var dismiss
    var title: String
    var subtitle: String? = nil
    var selected: Bool
    var action: () -> Void

    var body: some View {
        Button {
            action()
            dismiss()
        } label: {
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text(title).foregroundStyle(.primary)
                    if let subtitle, !subtitle.isEmpty {
                        Text(subtitle).font(.caption).foregroundStyle(.secondary)
                    }
                }
                Spacer()
                if selected { Image(systemName: "checkmark").foregroundStyle(Theme.accent) }
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(selected ? [.isSelected] : [])
    }
}

/// Appears on Home only during an active override. Does not replace normal controls.
struct SongAuditionHomeStatus: View {
    @Environment(EngineController.self) private var engine

    var body: some View {
        if let audition = engine.songAudition {
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 12) { label(audition.song.title); exitButton }
                VStack(alignment: .leading, spacing: 6) { label(audition.song.title); exitButton }
            }
            .font(.caption)
            .frame(maxWidth: 640)
            .padding(.horizontal, 26)
            .padding(.bottom, 6)
        }
    }

    private func label(_ title: String) -> some View {
        Label("Auditioning: \(title)", systemImage: "waveform")
            .foregroundStyle(.white)
            .fixedSize(horizontal: true, vertical: false)
    }

    private var exitButton: some View {
        Button("Return to Automatic") { engine.returnToAutomatic() }
            .buttonStyle(.bordered)
            .tint(HomeView.lavender)
    }
}
