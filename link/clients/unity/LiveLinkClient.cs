// Live link client for Unity: receives the character from the Kinetik editor while it is edited.
// Put this file into Assets, add the component to a GameObject and listen to `snapshotReceived`
// (it gets the folder the files were written to). With spine-unity in the project, add
// LIVE_LINK_SPINE_UNITY to Player Settings > Scripting Define Symbols and set `skeletonAnimation`:
// it gets the new character after every edit and follows the animation shown in the editor.
// Protocol: link/PROTOCOL.md in the Kinetik repository.
// MIT License, Copyright (c) 2026 the Kinetik authors.

using System;
using System.IO;
using System.Net.Sockets;
using System.Text;
using UnityEngine;
using UnityEngine.Events;

public class LiveLinkClient : MonoBehaviour
{
    const int ProtocolVersion = 1;

    [Serializable] public class SnapshotEvent : UnityEvent<string, string> { }  // folder, skeleton name
    [Serializable] public class PlaybackEvent : UnityEvent<string, float, bool> { }  // animation, seconds, playing

    public string host = "127.0.0.1";
    public int port = 7531;
    [Tooltip("Empty: a folder under Application.temporaryCachePath")]
    public string folder = "";
    public float retrySeconds = 2f;
    public SnapshotEvent snapshotReceived = new SnapshotEvent();
    public PlaybackEvent playbackChanged = new PlaybackEvent();
#if LIVE_LINK_SPINE_UNITY
    public Spine.Unity.SkeletonAnimation skeletonAnimation;
    public bool followEditor = true;
#endif

    [Serializable] class Page { public string name; public string png; }
    [Serializable] class Message
    {
        public string type;
        public string name;
        public string skeleton;
        public string atlas;
        public Page[] pages;
        public string animation;
        public int frame;
        public float seconds;
        public bool playing;
    }
    [Serializable] class Hello { public string type = "hello"; public int protocol = ProtocolVersion; public string name; }
    [Serializable] class PlayRequest { public string type = "play"; public string animation; }

    TcpClient client;
    NetworkStream stream;
    readonly StringBuilder incoming = new StringBuilder();
    readonly byte[] chunk = new byte[64 * 1024];
    readonly Decoder utf8 = Encoding.UTF8.GetDecoder();
    float retryLeft;

    string Folder => string.IsNullOrEmpty(folder) ? Path.Combine(Application.temporaryCachePath, "live_link") : folder;

    void Update()
    {
        if (stream == null)
        {
            retryLeft -= Time.unscaledDeltaTime;
            if (retryLeft <= 0f)
            {
                retryLeft = retrySeconds;
                Connect();
            }
            return;
        }
        try
        {
            while (stream.DataAvailable)
            {
                int count = stream.Read(chunk, 0, chunk.Length);
                if (count <= 0) { Disconnect(); return; }
                char[] text = new char[utf8.GetCharCount(chunk, 0, count)];
                utf8.GetChars(chunk, 0, count, text, 0);
                incoming.Append(text);
            }
            HandleLines();
        }
        catch (Exception) { Disconnect(); }
    }

    void OnDestroy() => Disconnect();

    /// Asks the editor to show and play an animation.
    public void RequestPlay(string animation) => Send(JsonUtility.ToJson(new PlayRequest { animation = animation }));

    void Connect()
    {
        try
        {
            client = new TcpClient();
            client.Connect(host, port);  // on this computer it answers or refuses at once
            stream = client.GetStream();
            Send(JsonUtility.ToJson(new Hello { name = Application.productName }));
        }
        catch (Exception) { Disconnect(); }
    }

    void Disconnect()
    {
        stream?.Dispose();
        client?.Close();
        stream = null;
        client = null;
        incoming.Clear();
    }

    void Send(string json)
    {
        if (stream == null) return;
        byte[] bytes = Encoding.UTF8.GetBytes(json + "\n");
        stream.Write(bytes, 0, bytes.Length);
    }

    void HandleLines()
    {
        string text = incoming.ToString();
        int start = 0;
        for (int end = text.IndexOf('\n'); end >= 0; end = text.IndexOf('\n', start))
        {
            Handle(JsonUtility.FromJson<Message>(text.Substring(start, end - start)));
            start = end + 1;
        }
        incoming.Remove(0, start);
    }

    void Handle(Message message)
    {
        if (message == null) return;
        if (message.type == "snapshot")
        {
            WriteSnapshot(message);
        }
        else if (message.type == "playback")
        {
            playbackChanged.Invoke(message.animation, message.seconds, message.playing);
#if LIVE_LINK_SPINE_UNITY
            if (followEditor) ShowAnimation(message);
#endif
        }
    }

    void WriteSnapshot(Message message)
    {
        Directory.CreateDirectory(Folder);
        foreach (Page page in message.pages ?? new Page[0])
        {
            File.WriteAllBytes(Path.Combine(Folder, page.name), Convert.FromBase64String(page.png));
        }
        File.WriteAllText(Path.Combine(Folder, message.name + ".atlas"), message.atlas);
        File.WriteAllText(Path.Combine(Folder, message.name + ".json"), message.skeleton);
#if LIVE_LINK_SPINE_UNITY
        Reload(message);
#endif
        snapshotReceived.Invoke(Folder, message.name);
    }

#if LIVE_LINK_SPINE_UNITY
    // spine-unity's runtime loading: an atlas and skeleton data made from the received files.
    void Reload(Message message)
    {
        if (skeletonAnimation == null) return;
        var textures = new Texture2D[message.pages.Length];
        for (int i = 0; i < textures.Length; ++i)
        {
            textures[i] = new Texture2D(2, 2);
            textures[i].LoadImage(Convert.FromBase64String(message.pages[i].png));
            textures[i].name = Path.GetFileNameWithoutExtension(message.pages[i].name);
        }
        Material material = skeletonAnimation.SkeletonDataAsset != null
            ? skeletonAnimation.SkeletonDataAsset.atlasAssets[0].PrimaryMaterial
            : new Material(Shader.Find("Spine/Skeleton"));
        var atlas = Spine.Unity.SpineAtlasAsset.CreateRuntimeInstance(new TextAsset(message.atlas), textures, material, true);
        var data = Spine.Unity.SkeletonDataAsset.CreateRuntimeInstance(new TextAsset(message.skeleton), atlas, true);
        skeletonAnimation.skeletonDataAsset = data;
        skeletonAnimation.Initialize(true);
    }

    void ShowAnimation(Message message)
    {
        if (skeletonAnimation == null || !skeletonAnimation.valid || string.IsNullOrEmpty(message.animation)) return;
        var state = skeletonAnimation.AnimationState;
        var entry = state.GetCurrent(0);
        if (entry == null || entry.Animation.Name != message.animation)
            entry = state.SetAnimation(0, message.animation, true);
        entry.TrackTime = message.seconds;
        entry.TimeScale = message.playing ? 1f : 0f;
    }
#endif
}
